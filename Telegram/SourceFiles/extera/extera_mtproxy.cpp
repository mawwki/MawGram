#include "extera/extera_mtproxy.h"

#include "extera/extera_config.h"
#include "extera/extera_ws_proxy.h"
#include "extera/maw_optimization.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "base/timer.h"
#include "base/debug_log.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMap>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QTcpSocket>

#include <algorithm>
#include <array>
#include <vector>

namespace Extera::MtProxy {
namespace {

constexpr auto kRefreshInterval = crl::time(6 * 60 * 60 * 1000);
constexpr auto kHealthInterval = crl::time(45 * 1000);
constexpr auto kHealthProbeTimeout = 4000;
constexpr auto kConnectTimeout = 2500;
constexpr auto kValidateParallel = 16;
constexpr auto kMaxStoredProxies = 40;
constexpr auto kFetchTimeout = 15000;

const auto kSources = std::array{
	"https://t.me/s/ProxyMTProto",
	"https://telegram.me/s/ProxyMTProto",
	"https://tg.i-c-a.su/rss/ProxyMTProto",
	"https://r.jina.ai/https://t.me/s/ProxyMTProto",
};

struct Entry {
	MTP::ProxyData proxy;
	int latencyMs = 0;
};

struct State {
	std::unique_ptr<base::Timer> periodicTimer;
	std::unique_ptr<base::Timer> healthTimer;
	QPointer<QNetworkReply> activeReply;
	std::vector<Entry> proxies;
	int totalCandidates = 0;
	QString lastError;
	qint64 lastUpdated = 0;

	bool started = false;
	bool refreshing = false;
	int sourceIndex = 0;
	quint64 fetchGeneration = 0;
	std::vector<std::function<void()>> refreshCallbacks;

	std::vector<MTP::ProxyData> candidates;
	std::vector<Entry> validated;
	size_t validationNext = 0;
	int validationInFlight = 0;
	quint64 validationGeneration = 0;

	bool explicitActive = false;
	bool fallbackActive = false;
	MTP::ProxyData activeProxy;
	MTP::ProxyData savedProxy;
	MTP::ProxyData::Settings savedSettings = MTP::ProxyData::Settings::Disabled;
	bool hasSaved = false;
	int activeFailures = 0;
	bool healthChecking = false;
	bool pendingActivateBest = false;
	bool pendingActivateFallback = false;
};

State &Instance() {
	static auto result = State();
	return result;
}

void ActivateBestNow();
void ActivateFallbackNow();
void RefreshNow();
void RestoreActiveInternal();

[[nodiscard]] bool CurrentEnabledEquals(const MTP::ProxyData &proxy) {
	if (!Core::IsAppLaunched() || !proxy.valid()) {
		return false;
	}
	const auto &settings = Core::App().settings().proxy();
	return settings.isEnabled() && (settings.selected() == proxy);
}

[[nodiscard]] QString NormalizeSecret(QString secret) {
	secret = secret.trimmed();
	secret.replace('+', '-');
	secret.replace('/', '_');
	const auto isHex = [&] {
		if (secret.isEmpty() || (secret.size() % 2)) {
			return false;
		}
		for (const auto &ch : secret) {
			const auto c = ch.unicode();
			const auto hex = (c >= '0' && c <= '9')
				|| (c >= 'a' && c <= 'f')
				|| (c >= 'A' && c <= 'F');
			if (!hex) {
				return false;
			}
		}
		return true;
	}();
	if (isHex) {
		secret = secret.toLower();
	}
	return secret;
}

[[nodiscard]] QString NormalizeHost(QString host) {
	host = host.trimmed();
	if (host.startsWith('[') && host.endsWith(']') && host.size() > 2) {
		host = host.mid(1, host.size() - 2);
	}
	while (host.endsWith('.')) {
		host.chop(1);
	}
	host = host.toLower();
	if (host.isEmpty() || host.size() > 255) {
		return {};
	}
	if (host.contains(' ') || host.contains('/') || host.contains('@')
		|| host.contains('?') || host.contains('#')) {
		return {};
	}
	return host;
}

void AddCandidate(
		const QString &rawHost,
		const QString &rawPort,
		const QString &rawSecret,
		std::vector<MTP::ProxyData> &out,
		QSet<QString> &seen) {
	const auto host = NormalizeHost(rawHost);
	if (host.isEmpty()) {
		return;
	}
	auto ok = false;
	const auto port = rawPort.trimmed().toUInt(&ok);
	if (!ok || !port || port > 65535) {
		return;
	}
	const auto secret = NormalizeSecret(rawSecret);
	if (secret.isEmpty()
		|| MTP::ProxyData::MtprotoPasswordStatus(secret)
			!= MTP::ProxyData::Status::Valid) {
		return;
	}
	const auto key = host
		+ u":"_q
		+ QString::number(port)
		+ u":"_q
		+ secret;
	if (seen.contains(key)) {
		return;
	}
	seen.insert(key);
	auto proxy = MTP::ProxyData();
	proxy.type = MTP::ProxyData::Type::Mtproto;
	proxy.host = host;
	proxy.port = uint32(port);
	proxy.password = secret;
	out.push_back(std::move(proxy));
}

[[nodiscard]] QString DecodeHtml(const QString &input) {
	QString result;
	result.reserve(input.size());
	int last = 0;
	static const auto numeric = QRegularExpression(u"&#(x?[0-9A-Fa-f]+);"_q);
	auto it = numeric.globalMatch(input);
	while (it.hasNext()) {
		const auto match = it.next();
		result += input.mid(last, match.capturedStart() - last);
		const auto token = match.captured(1);
		auto ok = false;
		const auto code = token.startsWith(u'x', Qt::CaseInsensitive)
			? token.mid(1).toUInt(&ok, 16)
			: token.toUInt(&ok, 10);
		if (ok && code > 0 && code <= 0x10FFFF) {
			if (code <= 0xFFFF) {
				result += QChar(ushort(code));
			} else {
				const auto ucs = uint(code);
				result += QString::fromUcs4(&ucs, 1);
			}
		}
		last = match.capturedEnd();
	}
	result += input.mid(last);
	result.replace(u"&quot;"_q, u"\""_q, Qt::CaseInsensitive);
	result.replace(u"&apos;"_q, u"'"_q, Qt::CaseInsensitive);
	result.replace(u"&#39;"_q, u"'"_q, Qt::CaseInsensitive);
	result.replace(u"&lt;"_q, u"<"_q, Qt::CaseInsensitive);
	result.replace(u"&gt;"_q, u">"_q, Qt::CaseInsensitive);
	result.replace(u"&nbsp;"_q, u" "_q, Qt::CaseInsensitive);
	result.replace(u"&amp;"_q, u"&"_q, Qt::CaseInsensitive);
	return result;
}

[[nodiscard]] QString StripTags(const QString &input) {
	static const auto tags = QRegularExpression(u"<[^>]+>"_q);
	auto result = input;
	result.replace(tags, u" "_q);
	return result;
}

void ParseQuery(
		const QString &rawQuery,
		std::vector<MTP::ProxyData> &out,
		QSet<QString> &seen) {
	auto query = rawQuery;
	const auto hash = query.indexOf('#');
	if (hash >= 0) {
		query = query.left(hash);
	}
	auto params = QMap<QString, QString>();
	const auto parts = query.split('&', Qt::SkipEmptyParts);
	for (const auto &part : parts) {
		const auto eq = part.indexOf('=');
		if (eq <= 0) {
			continue;
		}
		const auto key = part.left(eq).trimmed().toLower();
		const auto value = QUrl::fromPercentEncoding(
			part.mid(eq + 1).trimmed().toUtf8());
		params.insert(key, value);
	}
	const auto server = params.value(u"server"_q);
	const auto port = params.value(u"port"_q);
	const auto secret = params.value(u"secret"_q);
	if (!server.isEmpty() && !port.isEmpty() && !secret.isEmpty()) {
		AddCandidate(server, port, secret, out, seen);
	}
}

[[nodiscard]] std::vector<MTP::ProxyData> ParseCandidates(const QString &html) {
	auto out = std::vector<MTP::ProxyData>();
	auto seen = QSet<QString>();
	const auto decoded = DecodeHtml(html);

	static const auto links = QRegularExpression(
		uR"((?:(?:https?:)?//)?(?:t\.me|telegram\.me|telegram\.dog)/proxy\?([^\s"'<>\)]+)|tg://proxy\?([^\s"'<>\)]+))"_q,
		QRegularExpression::CaseInsensitiveOption);
	auto it = links.globalMatch(decoded);
	while (it.hasNext()) {
		const auto match = it.next();
		auto query = match.captured(1);
		if (query.isEmpty()) {
			query = match.captured(2);
		}
		if (!query.isEmpty()) {
			ParseQuery(query, out, seen);
		}
	}

	const auto text = StripTags(decoded);
	static const auto blocks = QRegularExpression(
		uR"(Server\s*:\s*([^\s<>]+)[\s\S]{0,200}?Port\s*:\s*(\d{1,5})[\s\S]{0,200}?Secret\s*:\s*([A-Za-z0-9+/=_-]{16,200}))"_q,
		QRegularExpression::CaseInsensitiveOption);
	auto blockIt = blocks.globalMatch(text);
	while (blockIt.hasNext()) {
		const auto match = blockIt.next();
		AddCandidate(
			match.captured(1),
			match.captured(2),
			match.captured(3),
			out,
			seen);
	}
	return out;
}

void SaveList() {
	auto &state = Instance();
	QStringList lines;
	for (const auto &entry : state.proxies) {
		lines.push_back(entry.proxy.host
			+ u"\t"_q
			+ QString::number(entry.proxy.port)
			+ u"\t"_q
			+ entry.proxy.password
			+ u"\t"_q
			+ QString::number(entry.latencyMs));
	}
	Extera::Config::Instance().setString(
		u"mtproxy_list"_q,
		lines.join(u'\n'));
	Extera::Config::Instance().setInt(
		u"mtproxy_updated"_q,
		int(state.lastUpdated));
}

void LoadList() {
	auto &state = Instance();
	state.proxies.clear();
	const auto raw = Extera::String(u"mtproxy_list"_q);
	for (const auto &line : raw.split(u'\n', Qt::SkipEmptyParts)) {
		const auto parts = line.split(u'\t');
		if (parts.size() < 3) {
			continue;
		}
		const auto host = NormalizeHost(parts[0]);
		auto ok = false;
		const auto port = parts[1].toUInt(&ok);
		const auto secret = NormalizeSecret(parts[2]);
		if (host.isEmpty() || !ok || !port || port > 65535
			|| secret.isEmpty()
			|| MTP::ProxyData::MtprotoPasswordStatus(secret)
				!= MTP::ProxyData::Status::Valid) {
			continue;
		}
		auto proxy = MTP::ProxyData();
		proxy.type = MTP::ProxyData::Type::Mtproto;
		proxy.host = host;
		proxy.port = uint32(port);
		proxy.password = secret;
		state.proxies.push_back(Entry{
			std::move(proxy),
			(parts.size() > 3) ? parts[3].toInt() : 0,
		});
	}
	state.totalCandidates = int(state.proxies.size());
	state.lastUpdated = Extera::Int(u"mtproxy_updated"_q);
}

void FinishRefresh(bool ok, const QString &error) {
	auto &state = Instance();
	state.refreshing = false;
	state.activeReply = nullptr;
	if (!ok) {
		state.lastError = error;
	} else if (!state.validated.empty()) {
		state.lastError.clear();
	}
	auto callbacks = std::move(state.refreshCallbacks);
	state.refreshCallbacks.clear();
	for (const auto &callback : callbacks) {
		if (callback) {
			callback();
		}
	}
}

void PumpValidation(quint64 token);

void FinishValidation(quint64 token) {
	auto &state = Instance();
	if (state.validationGeneration != token || !state.refreshing) {
		return;
	}
	state.validationInFlight = 0;
	state.validationNext = 0;
	state.candidates.clear();
	auto validated = std::move(state.validated);
	state.validated.clear();
	std::sort(
		validated.begin(),
		validated.end(),
		[](const Entry &a, const Entry &b) {
			return a.latencyMs < b.latencyMs;
		});
	if (int(validated.size()) > kMaxStoredProxies) {
		validated.resize(kMaxStoredProxies);
	}
	if (validated.empty()) {
		state.lastError = state.totalCandidates > 0
			? u"Не найдено рабочих прокси (проверено "_q
				+ QString::number(state.totalCandidates)
				+ u")"_q
			: u"Не удалось найти прокси"_q;
	} else {
		state.proxies = std::move(validated);
		state.lastUpdated = QDateTime::currentSecsSinceEpoch();
		SaveList();
	}

	const auto pendingFallback = base::take(state.pendingActivateFallback);
	const auto pendingBest = base::take(state.pendingActivateBest);
	if (pendingFallback || state.fallbackActive) {
		if (!state.proxies.empty()) {
			ActivateFallbackNow();
		} else if (pendingFallback) {
			state.pendingActivateFallback = true;
		}
	}
	if (pendingBest || Enabled()) {
		if (!state.proxies.empty()) {
			ActivateBestNow();
		} else if (pendingBest) {
			state.pendingActivateBest = true;
		}
	}
	FinishRefresh(true, QString());
}

void PumpValidation(quint64 token) {
	auto &state = Instance();
	if (state.validationGeneration != token || !state.refreshing) {
		return;
	}
	while (state.validationInFlight < kValidateParallel
		&& state.validationNext < state.candidates.size()) {
		const auto proxy = state.candidates[state.validationNext++];
		++state.validationInFlight;
		auto socket = new QTcpSocket(qApp);
		auto elapsed = std::make_shared<QElapsedTimer>();
		elapsed->start();
		auto doneFlag = std::make_shared<bool>(false);
		const auto finish = [socket, token, elapsed, proxy, doneFlag](bool ok) {
			if (*doneFlag) {
				return;
			}
			*doneFlag = true;
			auto &st = Instance();
			if (st.validationGeneration == token && st.refreshing) {
				--st.validationInFlight;
				if (ok) {
					st.validated.push_back(Entry{
						proxy,
						int(elapsed->elapsed()),
					});
				}
				socket->disconnect();
				socket->abort();
				socket->deleteLater();
				PumpValidation(token);
			} else {
				socket->disconnect();
				socket->abort();
				socket->deleteLater();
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
			kConnectTimeout,
			socket,
			[finish] { finish(false); });
		socket->connectToHost(proxy.host, quint16(proxy.port));
	}
	if (state.validationInFlight == 0
		&& state.validationNext >= state.candidates.size()) {
		FinishValidation(token);
	}
}

void StartValidation(std::vector<MTP::ProxyData> candidates) {
	auto &state = Instance();
	++state.validationGeneration;
	const auto token = state.validationGeneration;
	state.candidates = std::move(candidates);
	state.validated.clear();
	state.validationNext = 0;
	state.validationInFlight = 0;
	state.totalCandidates = int(state.candidates.size());
	PumpValidation(token);
}

void FetchNextSource() {
	auto &state = Instance();
	if (!state.refreshing) {
		return;
	}
	if (state.sourceIndex >= int(std::size(kSources))) {
		FinishRefresh(
			false,
			state.lastError.isEmpty()
				? u"Не удалось получить список прокси"_q
				: state.lastError);
		return;
	}
	const auto url = QUrl(QString::fromLatin1(kSources[state.sourceIndex]));
	auto request = QNetworkRequest(url);
	request.setRawHeader(
		"User-Agent",
		"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
		"(KHTML, like Gecko) Chrome/124.0 Safari/537.36 MawGram");
	request.setTransferTimeout(kFetchTimeout);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = Extera::SharedNetworkManager()->get(request);
	state.activeReply = reply;
	const auto gen = state.fetchGeneration;
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		[reply, gen] {
			auto &st = Instance();
			if (st.activeReply == reply) {
				st.activeReply = nullptr;
			}
			const auto error = reply->error();
			const auto errorText = reply->errorString().left(160);
			const auto body = reply->readAll();
			reply->deleteLater();
			if (!st.refreshing || st.fetchGeneration != gen) {
				return;
			}
			if (error == QNetworkReply::NoError) {
				auto candidates = ParseCandidates(QString::fromUtf8(body));
				if (!candidates.empty()) {
					StartValidation(std::move(candidates));
					return;
				}
				st.lastError = u"Источник не содержит прокси"_q;
			} else {
				st.lastError = errorText;
			}
			++st.sourceIndex;
			FetchNextSource();
		});
}

void RefreshNow() {
	auto &state = Instance();
	if (state.refreshing) {
		return;
	}
	state.refreshing = true;
	state.sourceIndex = 0;
	state.lastError.clear();
	++state.fetchGeneration;
	FetchNextSource();
}

void RestoreActiveInternal() {
	auto &state = Instance();
	if (Core::IsAppLaunched() && state.activeProxy.valid()) {
		const auto &settings = Core::App().settings().proxy();
		if (settings.isEnabled() && settings.selected() == state.activeProxy) {
			if (state.hasSaved && state.savedProxy.valid()) {
				auto saved = state.savedSettings;
				if (saved == MTP::ProxyData::Settings::Enabled
					&& !state.savedProxy.valid()) {
					saved = MTP::ProxyData::Settings::Disabled;
				}
				Core::App().setCurrentProxy(state.savedProxy, saved);
			} else {
				Core::App().setCurrentProxy(
					state.activeProxy,
					MTP::ProxyData::Settings::Disabled);
			}
		}
	}
	state.activeProxy = MTP::ProxyData();
	state.explicitActive = false;
	state.fallbackActive = false;
	state.hasSaved = false;
	state.savedProxy = MTP::ProxyData();
	state.savedSettings = MTP::ProxyData::Settings::Disabled;
	state.activeFailures = 0;
}

void ActivateProxy(const MTP::ProxyData &proxy, bool fallback) {
	auto &state = Instance();
	if (!Core::IsAppLaunched() || !proxy.valid()) {
		return;
	}
	const auto &settings = Core::App().settings().proxy();
	const auto activeSelected = state.activeProxy.valid()
		&& settings.isEnabled()
		&& (settings.selected() == state.activeProxy);
	if (activeSelected && (settings.selected() == proxy)) {
		if (fallback) {
			state.fallbackActive = !Extera::Bool(u"mtproxy_use"_q);
			state.explicitActive = Extera::Bool(u"mtproxy_use"_q);
		} else {
			state.explicitActive = true;
			state.fallbackActive = false;
		}
		state.activeFailures = 0;
		return;
	}
	if (!activeSelected) {
		state.savedProxy = settings.selected();
		state.savedSettings = settings.settings();
		state.hasSaved = true;
		state.explicitActive = false;
		state.fallbackActive = false;
	}
	state.activeProxy = proxy;
	if (fallback) {
		state.fallbackActive = !Extera::Bool(u"mtproxy_use"_q);
		state.explicitActive = Extera::Bool(u"mtproxy_use"_q);
	} else {
		state.explicitActive = true;
		state.fallbackActive = false;
	}
	Core::App().setCurrentProxy(
		proxy,
		MTP::ProxyData::Settings::Enabled);
	state.activeFailures = 0;
	LOG(("MtProxy: activated %1:%2 as %3")
		.arg(proxy.host)
		.arg(proxy.port)
		.arg(fallback ? u"fallback"_q : u"primary"_q));
}

void ActivateBestNow() {
	auto &state = Instance();
	if (state.proxies.empty()) {
		return;
	}
	ActivateProxy(state.proxies.front().proxy, false);
}

void ActivateFallbackNow() {
	auto &state = Instance();
	if (!Extera::Bool(u"mtproxy_fallback"_q)) {
		return;
	}
	if (state.explicitActive || state.proxies.empty()) {
		return;
	}
	if (state.fallbackActive && CurrentEnabledEquals(state.activeProxy)) {
		return;
	}
	ActivateProxy(state.proxies.front().proxy, true);
}

void RotateActive() {
	auto &state = Instance();
	if (state.activeProxy.valid()) {
		for (const auto &entry : state.proxies) {
			if (entry.proxy == state.activeProxy) {
				continue;
			}
			const auto fallback = state.fallbackActive
				&& !state.explicitActive;
			if (fallback) {
				ActivateProxy(entry.proxy, true);
			} else {
				ActivateProxy(entry.proxy, false);
			}
			return;
		}
	}
	if (state.explicitActive || Enabled()) {
		state.pendingActivateBest = true;
	} else if (state.fallbackActive) {
		state.pendingActivateFallback = true;
	}
	RefreshNow();
}

void HealthCheckFinished(bool ok) {
	auto &state = Instance();
	state.healthChecking = false;
	if (ok) {
		state.activeFailures = 0;
		return;
	}
	if (++state.activeFailures >= 2) {
		state.activeFailures = 0;
		LOG(("MtProxy: active proxy failed health check, rotating"));
		RotateActive();
	}
}

void HealthTick() {
	auto &state = Instance();
	if (!Core::IsAppLaunched()
		|| state.healthChecking
		|| !state.activeProxy.valid()) {
		return;
	}
	const auto &settings = Core::App().settings().proxy();
	if (!settings.isEnabled() || !(settings.selected() == state.activeProxy)) {
		return;
	}
	state.healthChecking = true;
	auto socket = new QTcpSocket(qApp);
	auto doneFlag = std::make_shared<bool>(false);
	const auto finish = [socket, doneFlag](bool ok) {
		if (*doneFlag) {
			return;
		}
		*doneFlag = true;
		socket->disconnect();
		socket->abort();
		socket->deleteLater();
		HealthCheckFinished(ok);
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
	socket->connectToHost(state.activeProxy.host, quint16(state.activeProxy.port));
}

void EnsureTimers() {
	auto &state = Instance();
	if (!state.periodicTimer) {
		state.periodicTimer = std::make_unique<base::Timer>([] {
			if (Extera::Bool(u"mtproxy_auto"_q) || Enabled()) {
				RefreshNow();
			}
		});
		state.periodicTimer->callEach(kRefreshInterval);
	}
	if (!state.healthTimer) {
		state.healthTimer = std::make_unique<base::Timer>([] { HealthTick(); });
		state.healthTimer->callEach(kHealthInterval);
	}
}

} // namespace

bool Enabled() {
	return Extera::Bool(u"mtproxy_use"_q);
}

bool FallbackActive() {
	return Instance().fallbackActive;
}

int WorkingCount() {
	return int(Instance().proxies.size());
}

int TotalCount() {
	return Instance().totalCandidates;
}

QString StatusText() {
	auto &state = Instance();
	if (state.refreshing) {
		return u"Поиск и проверка рабочих MTProto-прокси…"_q;
	}
	if (state.proxies.empty()) {
		if (!state.lastError.isEmpty()) {
			return u"Нет рабочих прокси: "_q + state.lastError;
		}
		return u"Список прокси ещё не загружен"_q;
	}
	auto result = u"Рабочих прокси: "_q
		+ QString::number(state.proxies.size());
	if (state.totalCandidates > int(state.proxies.size())) {
		result += u" из "_q + QString::number(state.totalCandidates);
	}
	const auto &best = state.proxies.front();
	result += u" · лучший "_q
		+ best.proxy.host
		+ u":"_q
		+ QString::number(best.proxy.port);
	if (best.latencyMs > 0) {
		result += u" ("_q + QString::number(best.latencyMs) + u" мс)"_q;
	}
	if (!state.lastError.isEmpty()) {
		result += u" · "_q + state.lastError;
	}
	if (state.lastUpdated > 0) {
		result += u" · обновлено "_q
			+ QDateTime::fromSecsSinceEpoch(state.lastUpdated)
				.toString(u"HH:mm"_q);
	}
	if (state.fallbackActive) {
		result += u" · активен резервный прокси"_q;
	} else if (state.explicitActive) {
		result += u" · подключён"_q;
	}
	return result;
}

MTP::ProxyData BestProxy() {
	auto &state = Instance();
	return state.proxies.empty()
		? MTP::ProxyData()
		: state.proxies.front().proxy;
}

bool FrameworkActive() {
	auto &state = Instance();
	return state.activeProxy.valid()
		&& CurrentEnabledEquals(state.activeProxy);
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
	if (!state.started) {
		LoadList();
		state.started = true;
		EnsureTimers();
	}
	if (Enabled()) {
		if (state.proxies.empty()) {
			state.pendingActivateBest = true;
			if (!state.refreshing) {
				RefreshNow();
			}
		} else {
			ActivateBestNow();
			if (Extera::Bool(u"mtproxy_auto"_q) && !state.refreshing) {
				RefreshNow();
			}
		}
	} else if (Extera::Bool(u"mtproxy_auto"_q) && !state.refreshing) {
		QTimer::singleShot(1500, qApp, [] {
			auto &st = Instance();
			if (st.started
				&& !st.refreshing
				&& (Extera::Bool(u"mtproxy_auto"_q) || Enabled())) {
				RefreshNow();
			}
		});
	}
}

void Stop() {
	auto &state = Instance();
	state.started = false;
	++state.fetchGeneration;
	++state.validationGeneration;
	if (state.activeReply) {
		state.activeReply->disconnect();
		state.activeReply->abort();
		state.activeReply->deleteLater();
		state.activeReply = nullptr;
	}
	state.refreshing = false;
	state.candidates.clear();
	state.validated.clear();
	state.validationNext = 0;
	state.validationInFlight = 0;
	state.refreshCallbacks.clear();
	if (state.periodicTimer) {
		state.periodicTimer->cancel();
	}
	if (state.healthTimer) {
		state.healthTimer->cancel();
	}
	state.healthChecking = false;
	state.activeFailures = 0;
	state.pendingActivateBest = false;
	state.pendingActivateFallback = false;
	if (state.explicitActive || state.fallbackActive) {
		RestoreActiveInternal();
	}
}

void SetEnabled(bool enabled) {
	Extera::Config::Instance().setBool(u"mtproxy_use"_q, enabled);
	auto &state = Instance();
	if (enabled) {
		if (!state.started) {
			Start();
		} else if (state.proxies.empty()) {
			state.pendingActivateBest = true;
			if (!state.refreshing) {
				RefreshNow();
			}
		} else {
			ActivateBestNow();
			if (Extera::Bool(u"mtproxy_auto"_q) && !state.refreshing) {
				RefreshNow();
			}
		}
	} else {
		state.pendingActivateBest = false;
		if (state.explicitActive) {
			RestoreActiveInternal();
		}
	}
}

void Refresh(std::function<void()> done) {
	auto &state = Instance();
	if (done) {
		state.refreshCallbacks.push_back(std::move(done));
	}
	if (state.refreshing) {
		return;
	}
	EnsureTimers();
	RefreshNow();
}

void ActivateBest() {
	auto &state = Instance();
	if (state.proxies.empty()) {
		state.pendingActivateBest = true;
		RefreshNow();
		return;
	}
	ActivateBestNow();
}

void ActivateFallback() {
	auto &state = Instance();
	if (!Extera::Bool(u"mtproxy_fallback"_q)) {
		return;
	}
	if (state.explicitActive) {
		return;
	}
	if (state.proxies.empty()) {
		state.pendingActivateFallback = true;
		RefreshNow();
		return;
	}
	ActivateFallbackNow();
}

void DeactivateFallback() {
	auto &state = Instance();
	if (!state.fallbackActive) {
		return;
	}
	if (Extera::Bool(u"mtproxy_use"_q)) {
		state.fallbackActive = false;
		state.explicitActive = true;
		return;
	}
	RestoreActiveInternal();
}

} // namespace Extera::MtProxy
