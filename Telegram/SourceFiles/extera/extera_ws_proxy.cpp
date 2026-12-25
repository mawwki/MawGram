#include "extera/extera_ws_proxy.h"

#include <QtCore/QDir>
#include <QtCore/QProcess>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QElapsedTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "extera/extera_config.h"
#include "extera/extera_mtproxy.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "mtproto/mtproto_proxy_data.h"
#include "base/timer.h"
#include "platform/platform_specific.h"
#include "base/debug_log.h"

namespace Extera::WsProxy {
namespace {

constexpr auto kDefaultPort = 1443;
constexpr auto kPortAttempts = 20;
constexpr auto kRestartBaseDelay = 1500;
constexpr auto kHealthInterval = crl::time(10000);
constexpr auto kHealthProbeTimeout = 2500;
constexpr auto kReadyTimeoutAttempts = 240;
constexpr auto kProbeTimeout = 1500;
constexpr auto kAutoProbeTimeout = 1600;

struct AutoProfile {
	bool valid = false;
	int pool = 4;
	int bufferKb = 256;
	bool cf = true;
	bool h2 = true;
	bool secure = true;
	bool restricted = false;
	int reachable = 0;
	int latencyMs = 0;
	QString summary;
};

struct State {
	QProcess *process = nullptr;
	MTP::ProxyData proxy;
	std::unique_ptr<base::Timer> restartTimer;
	std::unique_ptr<base::Timer> readyTimer;
	std::unique_ptr<base::Timer> healthTimer;
	quint64 generation = 0;
	quint64 probeGeneration = 0;
	int readyAttempts = 0;
	int failures = 0;
	int healthFailures = 0;
	bool stopping = false;
	bool probing = false;
	bool ready = false;
	bool started = false;
	bool restartScheduled = false;
	bool useFallbackInterpreter = false;
	bool autoProbing = false;
	bool healthProbing = false;
	int autoProbePending = 0;
	int autoReachable = 0;
	qint64 autoLatencySum = 0;
	QString lastError;
	QString recentLog;
	AutoProfile autoProfile;
};

State &Instance() {
	static auto result = State();
	return result;
}

[[nodiscard]] QString PythonDir() {
#ifdef Q_OS_MAC
	const auto resources = cExeDir() + u"../Resources/python/"_q;
	if (QFile::exists(resources + u"tgws/exd_tgws.py"_q)) {
		return resources;
	}
#endif
	return cExeDir() + u"python/"_q;
}

[[nodiscard]] QString FallbackInterpreter() {
#ifdef Q_OS_WIN
	const auto bundledDir = QDir::cleanPath(PythonDir());
	for (const auto &name : { u"pythonw.exe"_q, u"python.exe"_q }) {
		const auto found = QStandardPaths::findExecutable(name);
		if (!found.isEmpty()
			&& !QDir::cleanPath(found).startsWith(bundledDir, Qt::CaseInsensitive)) {
			return found;
		}
	}
	return QString();
#else
	return QStandardPaths::findExecutable(u"python3"_q);
#endif
}

[[nodiscard]] QString Interpreter() {
#ifdef Q_OS_WIN
	const auto bundled = PythonDir() + u"pythonw.exe"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	return FallbackInterpreter();
#else
	for (const auto &candidate : {
			cExeDir() + u"python311/bin/python3"_q,
			PythonDir() + u"bin/python3"_q }) {
		if (QFile::exists(candidate)) {
			return candidate;
		}
	}
	const auto system = QStandardPaths::findExecutable(u"python3"_q);
	return system.isEmpty() ? (cExeDir() + u"python311/bin/python3"_q) : system;
#endif
}

[[nodiscard]] QString Script() {
	return PythonDir() + u"tgws/exd_tgws.py"_q;
}

[[nodiscard]] QString Secret() {
	auto secret = Extera::String(u"ws_proxy_secret"_q);
	if (secret.size() != 32) {
		auto bytes = QByteArray(16, Qt::Uninitialized);
		QRandomGenerator::system()->fillRange(
			reinterpret_cast<quint32*>(bytes.data()),
			bytes.size() / int(sizeof(quint32)));
		secret = QString::fromLatin1(bytes.toHex());
		Extera::Config::Instance().setString(u"ws_proxy_secret"_q, secret);
	}
	return secret;
}

[[nodiscard]] bool PortFree(int port) {
	auto server = QTcpServer();
	return server.listen(QHostAddress::LocalHost, port);
}

[[nodiscard]] int ChoosePort() {
	const auto saved = Extera::Int(u"ws_proxy_port"_q);
	const auto start = saved ? saved : kDefaultPort;
	for (auto i = 0; i != kPortAttempts; ++i) {
		if (PortFree(start + i)) {
			Extera::Config::Instance().setInt(u"ws_proxy_port"_q, start + i);
			return start + i;
		}
	}
	return start;
}

[[nodiscard]] bool IsOurs(const MTP::ProxyData &proxy) {
	return proxy.type == MTP::ProxyData::Type::Mtproto
		&& proxy.host == u"127.0.0.1"_q
		&& proxy.password.contains(Secret());
}

void DisableOurProxyIfActive() {
	if (!Core::IsAppLaunched()) {
		return;
	}
	const auto &settings = Core::App().settings().proxy();
	if (settings.isEnabled() && IsOurs(settings.selected())) {
		Core::App().setCurrentProxy(
			settings.selected(),
			MTP::ProxyData::Settings::Disabled);
	}
}

[[nodiscard]] int TotalMemoryMb() {
#ifdef Q_OS_WIN
	auto status = MEMORYSTATUSEX();
	status.dwLength = sizeof(status);
	if (GlobalMemoryStatusEx(&status)) {
		return int(status.ullTotalPhys / (1024 * 1024));
	}
	return 0;
#elif defined(Q_OS_LINUX)
	auto file = QFile(u"/proc/meminfo"_q);
	if (file.open(QIODevice::ReadOnly)) {
		while (!file.atEnd()) {
			const auto line = file.readLine();
			if (line.startsWith("MemTotal:")) {
				const auto parts = QString::fromLatin1(line)
					.simplified()
					.split(u' ');
				if (parts.size() >= 2) {
					return int(parts[1].toLongLong() / 1024);
				}
			}
		}
	}
	return 0;
#else
	return 0;
#endif
}

[[nodiscard]] AutoProfile BuildAutoProfile(int reachable, qint64 latencySum) {
	const auto cores = std::max(1, QThread::idealThreadCount());
	const auto memoryMb = TotalMemoryMb();
	auto tier = 1;
	if ((memoryMb > 0 && memoryMb < 4096)
		|| (cores <= 2 && (memoryMb == 0 || memoryMb < 6144))) {
		tier = 0;
	} else if (cores >= 6 && (memoryMb == 0 || memoryMb >= 8192)) {
		tier = 2;
	}
	auto profile = AutoProfile();
	profile.valid = true;
	auto tierLabel = u"средний ПК"_q;
	if (tier == 0) {
		profile.pool = 2;
		profile.bufferKb = 128;
		tierLabel = u"слабый ПК"_q;
	} else if (tier == 2) {
		profile.pool = 5;
		profile.bufferKb = 384;
		tierLabel = u"мощный ПК"_q;
	} else {
		profile.pool = 4;
		profile.bufferKb = 256;
	}
	profile.cf = true;
	profile.h2 = true;
	profile.secure = true;
	profile.reachable = reachable;
	profile.latencyMs = reachable ? int(latencySum / reachable) : 0;
	profile.restricted = (reachable == 0);
	auto summary = u"Автонастройка: "_q + tierLabel
		+ u" ("_q + QString::number(cores) + u" ядер"_q;
	if (memoryMb > 0) {
		summary += u", "_q
			+ QString::number(memoryMb / 1024.0, 'f', 1)
			+ u" ГБ"_q;
	}
	summary += u"), "_q;
	if (reachable > 0) {
		summary += u"прямой доступ "_q
			+ QString::number(reachable)
			+ u"/5"_q;
		if (profile.latencyMs > 0) {
			summary += u" ("_q
				+ QString::number(profile.latencyMs)
				+ u" мс)"_q;
		}
	} else {
		summary += u"прямой доступ ограничен"_q;
	}
	summary += u" — пул "_q + QString::number(profile.pool)
		+ u", буфер "_q + QString::number(profile.bufferKb)
		+ u" КБ, Cloudflare/H2 резерв включён"_q;
	profile.summary = summary;
	return profile;
}

void Launch();
void StartAutoConfig();
void BeginStart();
void ShutdownProcess(bool disableProxy);

void HealthTick() {
	auto &state = Instance();
	if (state.stopping
		|| !state.ready
		|| !state.process
		|| state.healthProbing) {
		return;
	}
	const auto gen = state.generation;
	const auto port = int(state.proxy.port);
	state.healthProbing = true;
	auto socket = new QTcpSocket(qApp);
	auto doneFlag = std::make_shared<bool>(false);
	const auto finish = [socket, gen, doneFlag](bool ok) {
		if (*doneFlag) {
			return;
		}
		*doneFlag = true;
		socket->disconnect();
		socket->abort();
		socket->deleteLater();
		auto &st = Instance();
		if (st.generation != gen || st.stopping) {
			return;
		}
		st.healthProbing = false;
		if (ok) {
			st.healthFailures = 0;
			return;
		}
		if (++st.healthFailures >= 3) {
			st.healthFailures = 0;
			st.lastError = u"Прокси перестал отвечать — перезапуск"_q;
			LOG(("WsProxy: health check failed, restarting process"));
			if (st.process) {
				st.process->kill();
			}
		}
	};
	QObject::connect(
		socket,
		&QTcpSocket::connected,
		socket,
		[finish] { finish(true); });
	QObject::connect(
		socket,
		&QTcpSocket::errorOccurred,
		socket,
		[finish](QAbstractSocket::SocketError) { finish(false); });
	QTimer::singleShot(
		kHealthProbeTimeout,
		socket,
		[finish] { finish(false); });
	socket->connectToHost(QHostAddress::LocalHost, quint16(port));
}

void ProbeReady(QProcess *process, int port, quint64 gen) {
	auto &state = Instance();
	if (state.stopping
		|| state.generation != gen
		|| state.process != process
		|| state.probing
		|| state.ready) {
		return;
	}
	if (++state.readyAttempts > kReadyTimeoutAttempts) {
		if (state.readyTimer) {
			state.readyTimer->cancel();
		}
		state.probing = false;
		state.lastError = u"Прокси не запустился за 12 секунд"_q;
		LOG(("WsProxy: ready timeout, killing process"));
		if (state.process == process) {
			state.process->kill();
		}
		return;
	}
	state.probing = true;
	auto socket = new QTcpSocket(process);
	auto doneFlag = std::make_shared<bool>(false);
	const auto finish = [socket, process, gen, doneFlag, port](bool ok) {
		if (*doneFlag) {
			return;
		}
		*doneFlag = true;
		socket->disconnect();
		socket->abort();
		socket->deleteLater();
		auto &st = Instance();
		if (st.stopping || st.generation != gen || st.process != process) {
			return;
		}
		st.probing = false;
		if (!ok) {
			return;
		}
		if (st.readyTimer) {
			st.readyTimer->cancel();
		}
		st.ready = true;
		st.failures = 0;
		st.readyAttempts = 0;
		st.healthFailures = 0;
		st.lastError.clear();
		Extera::MtProxy::DeactivateFallback();
		if (Core::IsAppLaunched()) {
			Core::App().setCurrentProxy(
				st.proxy,
				MTP::ProxyData::Settings::Enabled);
		}
		if (!st.healthTimer) {
			st.healthTimer = std::make_unique<base::Timer>([] {
				HealthTick();
			});
		}
		st.healthTimer->cancel();
		st.healthTimer->callEach(kHealthInterval);
		LOG(("WsProxy: ready on 127.0.0.1:%1").arg(port));
	};
	QObject::connect(
		socket,
		&QTcpSocket::connected,
		socket,
		[finish] { finish(true); });
	QObject::connect(
		socket,
		&QTcpSocket::errorOccurred,
		socket,
		[finish](QAbstractSocket::SocketError) { finish(false); });
	QTimer::singleShot(kProbeTimeout, socket, [finish] { finish(false); });
	socket->connectToHost(QHostAddress::LocalHost, quint16(port));
}

void ScheduleRestart() {
	auto &state = Instance();
	if (state.stopping || !Enabled()) {
		return;
	}
	++state.failures;
	if (state.failures >= 2 && Extera::Bool(u"mtproxy_fallback"_q)) {
		Extera::MtProxy::ActivateFallback();
	}
	const auto shift = std::min(state.failures - 1, 4);
	const auto delay = crl::time(std::min<qint64>(
		30000,
		qint64(kRestartBaseDelay) * (qint64(1) << shift)));
	if (!state.restartTimer) {
		state.restartTimer = std::make_unique<base::Timer>([] {
			Instance().restartScheduled = false;
			Launch();
		});
	}
	state.restartScheduled = true;
	state.restartTimer->callOnce(delay);
	LOG(("WsProxy: restart #%1 in %2 ms")
		.arg(state.failures)
		.arg(delay));
}

void Launch() {
	auto &state = Instance();
	if (state.process || !Available() || state.stopping || !Enabled()) {
		return;
	}
	state.stopping = false;
	state.restartScheduled = false;
	state.ready = false;
	state.readyAttempts = 0;
	state.probing = false;
	state.healthProbing = false;
	state.healthFailures = 0;
	state.lastError.clear();
	state.recentLog.clear();

	const auto autoOn = Extera::Bool(u"ws_proxy_auto"_q)
		&& state.autoProfile.valid;
	const auto port = ChoosePort();
	const auto secret = Secret();
	state.proxy = MTP::ProxyData();
	state.proxy.type = MTP::ProxyData::Type::Mtproto;
	state.proxy.host = u"127.0.0.1"_q;
	state.proxy.port = uint32(port);
	const auto fakeTls = Extera::String(u"ws_proxy_fake_tls"_q).trimmed();
	state.proxy.password = fakeTls.isEmpty()
		? (u"dd"_q + secret)
		: (u"ee"_q + secret + QString::fromLatin1(fakeTls.toUtf8().toHex()));
	auto extra = QStringList();
	const auto list = [](const QString &key) {
		return Extera::String(key).split(
			QRegularExpression(u"[\\s,;]+"_q),
			Qt::SkipEmptyParts);
	};
	for (const auto &dc : list(u"ws_proxy_dc_ip"_q)) {
		extra << u"--dc-ip"_q << dc;
	}
	const auto pool = std::clamp(
		autoOn
			? state.autoProfile.pool
			: Extera::Int(u"ws_proxy_pool"_q),
		0,
		64);
	const auto bufferKb = std::clamp(
		autoOn
			? state.autoProfile.bufferKb
			: Extera::Int(u"ws_proxy_buf_kb"_q),
		4,
		65536);
	extra << u"--buf-kb"_q << QString::number(bufferKb);
	extra << u"--pool-size"_q << QString::number(pool);

	auto cf = autoOn
		? state.autoProfile.cf
		: Extera::Bool(u"ws_proxy_cf"_q);
	auto h2 = autoOn
		? state.autoProfile.h2
		: Extera::Bool(u"ws_proxy_h2"_q);
	const auto secure = autoOn
		? state.autoProfile.secure
		: Extera::Bool(u"ws_proxy_secure"_q);
	auto noCf = !cf;
	auto noH2 = !h2;
	if (state.failures >= 7) {
		noCf = true;
		noH2 = true;
	} else if (state.failures >= 5) {
		noCf = true;
		noH2 = false;
	} else if (state.failures >= 3) {
		noH2 = true;
	}
	if (noCf) {
		extra << u"--no-cfproxy"_q;
	}
	for (const auto &domain : list(u"ws_proxy_cf_domain"_q)) {
		extra << u"--cfproxy-domain"_q << domain;
	}
	for (const auto &domain : list(u"ws_proxy_cf_worker"_q)) {
		extra << u"--cfproxy-worker-domain"_q << domain;
	}
	if (noH2) {
		extra << u"--no-h2"_q;
	}
	if (!secure) {
		extra << u"--no-secure"_q;
	}
	if (!fakeTls.isEmpty()) {
		extra << u"--fake-tls-domain"_q << fakeTls;
	}
	if (Extera::Bool(u"ws_proxy_log"_q)) {
		extra << u"--log-file"_q << (cWorkingDir() + u"tdata/tgws.log"_q);
	}

	const auto process = new QProcess(qApp);
	state.process = process;
	process->setWorkingDirectory(PythonDir());
	auto program = Interpreter();
	if (state.useFallbackInterpreter) {
		if (const auto fb = FallbackInterpreter(); !fb.isEmpty()) {
			program = fb;
		}
	}
	auto environment = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
	environment.insert(u"EXD_TGWS_LIB"_q, PythonDir() + u"Lib/site-packages"_q);
	if (!state.useFallbackInterpreter) {
		const auto pyDir = QDir::toNativeSeparators(PythonDir());
		const auto dllDir = QDir::toNativeSeparators(PythonDir() + u"DLLs"_q);
		const auto oldPath = environment.value(u"PATH"_q);
		environment.insert(u"PATH"_q, dllDir + u";"_q + pyDir + u";"_q + oldPath);
	}
#else
	environment.insert(u"EXD_TGWS_LIB"_q, psAppDataPath() + u"tgws-lib"_q);
#endif
	process->setProcessEnvironment(environment);
	process->setProgram(program);
	process->setArguments(QStringList{
		u"-I"_q,
		Script(),
		QString::number(QCoreApplication::applicationPid()),
		u"--port"_q,
		QString::number(port),
		u"--secret"_q,
		secret,
	} + extra);
	process->setStandardOutputFile(QProcess::nullDevice());
	const auto gen = ++state.generation;
	QObject::connect(process, &QProcess::readyReadStandardError, process, [=] {
		auto &st = Instance();
		if (st.generation != gen || st.process != process) {
			return;
		}
		const auto chunk = QString::fromUtf8(process->readAllStandardError());
		if (chunk.isEmpty()) {
			return;
		}
		st.recentLog += chunk;
		if (st.recentLog.size() > 6000) {
			st.recentLog = st.recentLog.right(6000);
		}
	});
	QObject::connect(process, &QProcess::started, [=] {
		auto &st = Instance();
		if (st.stopping || st.generation != gen || st.process != process) {
			return;
		}
		st.readyTimer = std::make_unique<base::Timer>([=] {
			ProbeReady(process, port, gen);
		});
		st.readyTimer->callEach(50);
		ProbeReady(process, port, gen);
	});
	QObject::connect(
		process,
		&QProcess::finished,
		[=](int exitCode, QProcess::ExitStatus) {
			auto &state = Instance();
			if (state.process != process) {
				return;
			}
			const auto tail = QString::fromUtf8(process->readAllStandardError());
			if (!tail.isEmpty()) {
				state.recentLog += tail;
				if (state.recentLog.size() > 6000) {
					state.recentLog = state.recentLog.right(6000);
				}
			}
			const auto errText = state.recentLog.trimmed();
			if (!errText.isEmpty() || exitCode != 0) {
				LOG(("WsProxy: process exited (%1): %2")
					.arg(exitCode)
					.arg(errText.right(500)));
			}
			const auto wasReady = state.ready;
			++state.generation;
			state.probing = false;
			state.ready = false;
			state.healthProbing = false;
			state.healthFailures = 0;
			if (state.readyTimer) {
				state.readyTimer->cancel();
			}
			if (state.healthTimer) {
				state.healthTimer->cancel();
			}
			state.process = nullptr;
			process->deleteLater();
			DisableOurProxyIfActive();
			const auto lastLine = errText.section(u'\n', -1).trimmed();
			if (exitCode != 0) {
				state.lastError = lastLine.isEmpty()
					? (u"Процесс завершился с кодом "_q
						+ QString::number(exitCode))
					: lastLine.left(240);
			} else {
				state.lastError = wasReady
					? u"Прокси остановился"_q
					: u"Процесс неожиданно завершился"_q;
			}
			if (exitCode != 0
				&& !state.useFallbackInterpreter
				&& !FallbackInterpreter().isEmpty()) {
				state.useFallbackInterpreter = true;
				LOG(("WsProxy: switching to fallback Python interpreter"));
			}
			ScheduleRestart();
		});
	QObject::connect(
		process,
		&QProcess::errorOccurred,
		[=](QProcess::ProcessError error) {
			if (error != QProcess::FailedToStart) {
				return;
			}
			auto &state = Instance();
			if (state.process != process) {
				return;
			}
			const auto errorString = process->errorString();
			LOG(("WsProxy: failed to start: %1").arg(errorString));
			++state.generation;
			state.probing = false;
			state.ready = false;
			if (state.readyTimer) {
				state.readyTimer->cancel();
			}
			state.process = nullptr;
			process->deleteLater();
			DisableOurProxyIfActive();
			state.lastError = u"Не удалось запустить Python: "_q
				+ errorString.left(200);
			if (!state.useFallbackInterpreter
				&& !FallbackInterpreter().isEmpty()) {
				state.useFallbackInterpreter = true;
			}
			ScheduleRestart();
		});
	process->start();
}

void StartAutoConfig() {
	auto &state = Instance();
	if (!Extera::Bool(u"ws_proxy_auto"_q)) {
		state.autoProfile = AutoProfile();
		state.autoProfile.valid = true;
		state.autoProfile.summary =
			u"Автонастройка выключена — используются ручные параметры"_q;
		Launch();
		return;
	}
	const auto gen = ++state.probeGeneration;
	state.autoProbing = true;
	state.autoProbePending = 5;
	state.autoReachable = 0;
	state.autoLatencySum = 0;
	static const char *const hosts[] = {
		"kws1.web.telegram.org",
		"kws2.web.telegram.org",
		"kws3.web.telegram.org",
		"kws4.web.telegram.org",
		"kws5.web.telegram.org",
	};
	for (const auto *host : hosts) {
		auto socket = new QTcpSocket(qApp);
		auto elapsed = std::make_shared<QElapsedTimer>();
		elapsed->start();
		auto doneFlag = std::make_shared<bool>(false);
		const auto finish = [socket, gen, elapsed, doneFlag](bool ok) {
			if (*doneFlag) {
				return;
			}
			*doneFlag = true;
			socket->disconnect();
			socket->abort();
			socket->deleteLater();
			auto &st = Instance();
			if (st.probeGeneration != gen
				|| !st.autoProbing
				|| st.stopping) {
				return;
			}
			if (ok) {
				++st.autoReachable;
				st.autoLatencySum += elapsed->elapsed();
			}
			if (--st.autoProbePending <= 0) {
				st.autoProbePending = 0;
				st.autoProbing = false;
				st.autoProfile = BuildAutoProfile(
					st.autoReachable,
					st.autoLatencySum);
				if (!st.stopping && Enabled()) {
					Launch();
				}
			}
		};
		QObject::connect(
			socket,
			&QTcpSocket::connected,
			socket,
			[finish] { finish(true); });
		QObject::connect(
			socket,
			&QTcpSocket::errorOccurred,
			socket,
			[finish](QAbstractSocket::SocketError) { finish(false); });
		QTimer::singleShot(
			kAutoProbeTimeout,
			socket,
			[finish] { finish(false); });
		socket->connectToHost(QString::fromLatin1(host), 443);
	}
}

void BeginStart() {
	auto &state = Instance();
	if (state.stopping || !Available() || state.process) {
		return;
	}
	StartAutoConfig();
}

void ShutdownProcess(bool disableProxy) {
	auto &state = Instance();
	++state.generation;
	++state.probeGeneration;
	state.probing = false;
	state.ready = false;
	state.healthProbing = false;
	state.healthFailures = 0;
	state.restartScheduled = false;
	state.autoProbing = false;
	state.autoProbePending = 0;
	if (state.readyTimer) {
		state.readyTimer->cancel();
	}
	if (state.restartTimer) {
		state.restartTimer->cancel();
	}
	if (state.healthTimer) {
		state.healthTimer->cancel();
	}
	if (const auto process = base::take(state.process)) {
		process->disconnect();
		process->kill();
		process->waitForFinished(1000);
		process->deleteLater();
	}
	if (disableProxy) {
		DisableOurProxyIfActive();
	}
}

} // namespace

bool Available() {
	return QFile::exists(Interpreter()) && QFile::exists(Script());
}

bool Enabled() {
	return Available() && Extera::Bool(u"ws_proxy"_q);
}

bool Ready() {
	return Instance().ready;
}

QString StatusText() {
	auto &state = Instance();
	if (!Enabled()) {
		return u"Выключен"_q;
	}
	if (state.ready) {
		return u"Работает — 127.0.0.1:"_q
			+ QString::number(state.proxy.port);
	}
	if (state.stopping) {
		return u"Останавливается…"_q;
	}
	if (state.autoProbing) {
		return u"Автонастройка: проверка сети…"_q;
	}
	if (state.restartScheduled) {
		auto result = u"Перезапуск (ошибок: "_q
			+ QString::number(state.failures)
			+ u")…"_q;
		if (!state.lastError.isEmpty()) {
			result += u" "_q + state.lastError;
		}
		return result;
	}
	if (state.process) {
		return u"Запуск и проверка готовности…"_q;
	}
	if (!state.lastError.isEmpty()) {
		return u"Ошибка: "_q + state.lastError;
	}
	return u"Ожидание запуска"_q;
}

QString AutoSummary() {
	auto &state = Instance();
	if (!Extera::Bool(u"ws_proxy_auto"_q)) {
		return u"Автонастройка выключена"_q;
	}
	return state.autoProfile.summary.isEmpty()
		? u"Автонастройка включена"_q
		: state.autoProfile.summary;
}

void Start() {
	static auto quitHooked = false;
	if (!quitHooked && QCoreApplication::instance()) {
		quitHooked = true;
		QObject::connect(
			QCoreApplication::instance(),
			&QCoreApplication::aboutToQuit,
			[] { Stop(); });
	}
	auto &state = Instance();
	if (!Enabled()) {
		return;
	}
	if (state.started
		&& (state.process || state.autoProbing || state.restartScheduled)) {
		return;
	}
	state.started = true;
	state.stopping = false;
	state.failures = 0;
	state.healthFailures = 0;
	state.useFallbackInterpreter = false;
	state.lastError.clear();
	state.recentLog.clear();
	state.autoProfile = AutoProfile();
	BeginStart();
}

void Stop() {
	auto &state = Instance();
	state.stopping = true;
	state.started = false;
	ShutdownProcess(false);
	Extera::MtProxy::DeactivateFallback();
	DisableOurProxyIfActive();
}

void Restart() {
	auto &state = Instance();
	if (!Enabled()) {
		Stop();
		return;
	}
	state.stopping = false;
	ShutdownProcess(true);
	Extera::MtProxy::DeactivateFallback();
	DisableOurProxyIfActive();
	state.started = true;
	state.failures = 0;
	state.healthFailures = 0;
	state.readyAttempts = 0;
	state.useFallbackInterpreter = false;
	state.lastError.clear();
	state.recentLog.clear();
	state.autoProfile = AutoProfile();
	BeginStart();
}

void ForceRepair() {
	auto &state = Instance();
	if (!Enabled()) {
		return;
	}
	state.stopping = false;
	ShutdownProcess(true);
	Extera::MtProxy::DeactivateFallback();
	DisableOurProxyIfActive();
	state.started = true;
	state.failures = 0;
	state.healthFailures = 0;
	state.readyAttempts = 0;
	state.useFallbackInterpreter = false;
	state.lastError.clear();
	state.recentLog.clear();
	state.autoProfile = AutoProfile();
	BeginStart();
	Extera::MtProxy::Refresh();
}

void SetEnabled(bool enabled) {
	Extera::Config::Instance().setBool(u"ws_proxy"_q, enabled);
	if (enabled) {
		Start();
	} else {
		Stop();
	}
}

} // namespace Extera::WsProxy
