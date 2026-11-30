#include "extera/extera_update.h"
#include "core/application.h"
#include "extera/extera_config.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QProcess>
#include <QtCore/QCryptographicHash>
#include <QtCore/QUuid>
#include <QtCore/QDateTime>

#include "base/timer.h"
#include "core/version.h"
#include "ui/basic_click_handlers.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Extera::Update {
namespace {

constexpr auto kExteraBase = "0.5";
constexpr auto kExteraBaseNumber = AppVersion;
constexpr auto kExteraBuild = 0;
constexpr auto kExteraSuffix = " beta";
constexpr auto kCheckInterval = 6 * 60 * 60 * crl::time(1000);
constexpr auto kFirstCheckDelay = 10 * crl::time(1000);

struct State {
	QNetworkAccessManager *manager = nullptr;
	rpl::variable<bool> available = false;
	QString version;
	QString url;
	QString assetUrl;
	QString assetName;
	QString assetDigest;
	bool assetIsPortable = false;
	QString downloaded;
	QString notes;
	QDateTime published;
	bool prerelease = false;
	bool newer = false;
	rpl::variable<float64> progress = -1.;
	bool downloading = false;
	bool installAfterDownload = false;
	std::unique_ptr<base::Timer> timer;
};

State &Instance() {
	static auto result = State();
	return result;
}

[[nodiscard]] std::vector<int> Parse(QString version) {
	if (version.startsWith('v') || version.startsWith('V')) {
		version = version.mid(1);
	}
	auto result = std::vector<int>();
	for (const auto &part : version.split('.')) {
		auto digits = QString();
		for (const auto ch : part) {
			if (!ch.isDigit()) {
				break;
			}
			digits += ch;
		}
		result.push_back(digits.toInt());
	}
	while (result.size() < 4) {
		result.push_back(0);
	}
	return result;
}

[[nodiscard]] std::vector<int> Current() {
	return Parse(QString::fromLatin1(kExteraBase));
}

[[nodiscard]] bool HasUninstaller() {
	const auto dir = QCoreApplication::applicationDirPath();
	return QFile::exists(dir + u"/unins000.exe"_q);
}

[[nodiscard]] QString FileDigest(const QString &path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return QString();
	}
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	if (!hash.addData(&file)) {
		return QString();
	}
	return QString::fromLatin1(hash.result().toHex());
}

[[nodiscard]] QString EscapePsSingleQuoted(QString value) {
	return value.replace('\'', u"''"_q);
}

bool LaunchPortableUpdater(const QString &zipPath) {
	const auto info = QFileInfo(zipPath);
	const auto tempRoot = QDir::toNativeSeparators(info.absolutePath());
	const auto extractDir = QDir::toNativeSeparators(
		info.absolutePath() + u"/extracted"_q);
	const auto installDir = QDir::toNativeSeparators(
		QCoreApplication::applicationDirPath());
	const auto exePath = QDir::toNativeSeparators(
		QCoreApplication::applicationFilePath());
	const auto exeName = QFileInfo(exePath).fileName();
	const auto pid = QCoreApplication::applicationPid();

	const auto scriptPath = info.absolutePath() + u"/apply_update.ps1"_q;
	const auto script = QString::fromUtf8(
		"$ErrorActionPreference = 'Stop'\r\n"
		"$AppPid = %1\r\n"
		"$ZipPath = '%2'\r\n"
		"$ExtractDir = '%3'\r\n"
		"$InstallDir = '%4'\r\n"
		"$ExePath = '%5'\r\n"
		"$ExeName = '%6'\r\n"
		"$TempRoot = '%7'\r\n"
		"\r\n"
		"try { Wait-Process -Id $AppPid -Timeout 30 -ErrorAction SilentlyContinue } catch {}\r\n"
		"Start-Sleep -Milliseconds 450\r\n"
		"\r\n"
		"Add-Type -AssemblyName System.IO.Compression.FileSystem\r\n"
		"if (Test-Path $ExtractDir) { Remove-Item -Recurse -Force $ExtractDir -ErrorAction SilentlyContinue }\r\n"
		"[System.IO.Compression.ZipFile]::ExtractToDirectory($ZipPath, $ExtractDir)\r\n"
		"\r\n"
		"$SourceRoot = $ExtractDir\r\n"
		"$TopItems = @(Get-ChildItem -LiteralPath $ExtractDir)\r\n"
		"if ($TopItems.Count -eq 1 -and $TopItems[0].PSIsContainer) {\r\n"
		"    $SourceRoot = $TopItems[0].FullName\r\n"
		"}\r\n"
		"\r\n"
		"$SkipTop = @('tdata', 'extera_config.json', 'log.txt', 'DebugLogs', 'exd_crashes', 'plugins')\r\n"
		"function Copy-WithRetry([string]$Src, [string]$Dst) {\r\n"
		"    $dir = Split-Path -Parent $Dst\r\n"
		"    if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }\r\n"
		"    for ($attempt = 0; $attempt -lt 6; $attempt++) {\r\n"
		"        try {\r\n"
		"            Copy-Item -LiteralPath $Src -Destination $Dst -Force\r\n"
		"            return\r\n"
		"        } catch {\r\n"
		"            Start-Sleep -Milliseconds 350\r\n"
		"        }\r\n"
		"    }\r\n"
		"}\r\n"
		"\r\n"
		"$FoundExe = $null\r\n"
		"Get-ChildItem -LiteralPath $SourceRoot -Recurse -File | ForEach-Object {\r\n"
		"    $rel = $_.FullName.Substring($SourceRoot.Length).TrimStart('\\', '/')\r\n"
		"    $first = ($rel -split '[\\\\/]')[0]\r\n"
		"    if ($SkipTop -contains $first) { return }\r\n"
		"    $dest = Join-Path $InstallDir $rel\r\n"
		"    Copy-WithRetry $_.FullName $dest\r\n"
		"    if ($_.Name -ieq $ExeName) { $FoundExe = $dest }\r\n"
		"    elseif (-not $FoundExe -and ($_.Name -ieq 'MawGram.exe' -or $_.Name -ieq 'Telegram.exe')) { $FoundExe = $dest }\r\n"
		"}\r\n"
		"\r\n"
		"if ($FoundExe -and ($FoundExe -ine $ExePath) -and (Test-Path $FoundExe)) {\r\n"
		"    Copy-WithRetry $FoundExe $ExePath\r\n"
		"}\r\n"
		"\r\n"
		"if (Test-Path $ExePath) {\r\n"
		"    Start-Process -FilePath $ExePath -WorkingDirectory $InstallDir\r\n"
		"} elseif ($FoundExe -and (Test-Path $FoundExe)) {\r\n"
		"    Start-Process -FilePath $FoundExe -WorkingDirectory $InstallDir\r\n"
		"}\r\n"
		"\r\n"
		"Start-Sleep -Milliseconds 600\r\n"
		"Remove-Item -LiteralPath $TempRoot -Recurse -Force -ErrorAction SilentlyContinue\r\n")
		.arg(pid)
		.arg(EscapePsSingleQuoted(QDir::toNativeSeparators(zipPath)))
		.arg(EscapePsSingleQuoted(extractDir))
		.arg(EscapePsSingleQuoted(installDir))
		.arg(EscapePsSingleQuoted(exePath))
		.arg(EscapePsSingleQuoted(exeName))
		.arg(EscapePsSingleQuoted(tempRoot));

	auto file = QFile(scriptPath);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return false;
	}
	file.write(script.toUtf8());
	file.close();

	return QProcess::startDetached(u"powershell.exe"_q, {
		u"-NoProfile"_q,
		u"-NonInteractive"_q,
		u"-WindowStyle"_q,
		u"Hidden"_q,
		u"-ExecutionPolicy"_q,
		u"Bypass"_q,
		u"-File"_q,
		QDir::toNativeSeparators(scriptPath),
	});
}

void RunInstaller(const QString &path) {
	const auto &state = Instance();
	if (!state.assetDigest.isEmpty() && FileDigest(path) != state.assetDigest) {
		QFile::remove(path);
		Instance().downloaded = QString();
		Instance().progress = -1.;
		return;
	}
	Extera::Config::Instance().setString(u"maw_installed_tag"_q, state.version);
	Extera::Config::Instance().saveNow();

	auto started = false;
	if (state.assetIsPortable) {
		started = LaunchPortableUpdater(path);
	} else {
		const auto installDir = QDir::toNativeSeparators(
			QCoreApplication::applicationDirPath());
		started = QProcess::startDetached(path, {
			u"/SILENT"_q,
			u"/SUPPRESSMSGBOXES"_q,
			u"/NORESTART"_q,
			u"/CLOSEAPPLICATIONS"_q,
			u"/RESTARTAPPLICATIONS"_q,
			u"/DIR="_q + installDir,
		});
	}
	if (started) {
		Core::Quit();
	}
}

void Download(bool install) {
	auto &state = Instance();
	if (state.assetUrl.isEmpty()) {
		return;
	}
	state.installAfterDownload = state.installAfterDownload || install;
	if (!state.downloaded.isEmpty() && QFile::exists(state.downloaded)) {
		if (state.installAfterDownload) {
			RunInstaller(state.downloaded);
		}
		return;
	} else if (state.downloading) {
		return;
	}
	state.downloading = true;
	state.progress = 0.;
	if (!state.manager) {
		state.manager = new QNetworkAccessManager(qApp);
	}

	const auto folder = QDir::tempPath()
		+ u"/MawGram/update/"_q
		+ QUuid::createUuid().toString(QUuid::WithoutBraces);
	QDir().mkpath(folder);
	const auto finalPath = folder + '/' + state.assetName;
	const auto partPath = finalPath + u".part"_q;

	auto outFile = std::make_shared<QFile>(partPath);
	if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		state.downloading = false;
		state.progress = -1.;
		return;
	}
	auto hasher = std::make_shared<QCryptographicHash>(
		QCryptographicHash::Sha256);

	auto request = QNetworkRequest(QUrl(state.assetUrl));
	request.setRawHeader("User-Agent", "MawGram");
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = state.manager->get(request);
	QObject::connect(reply, &QNetworkReply::readyRead, [=] {
		const auto chunk = reply->readAll();
		if (!chunk.isEmpty() && outFile->isOpen()) {
			outFile->write(chunk);
			hasher->addData(chunk);
		}
	});
	QObject::connect(reply, &QNetworkReply::downloadProgress, [=](
			qint64 received,
			qint64 total) {
		if (total > 0) {
			Instance().progress = std::clamp(
				float64(received) / float64(total),
				0.,
				0.99);
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		if (outFile->isOpen()) {
			const auto tail = reply->readAll();
			if (!tail.isEmpty()) {
				outFile->write(tail);
				hasher->addData(tail);
			}
			outFile->flush();
			outFile->close();
		}
		auto &state = Instance();
		state.downloading = false;
		if (reply->error() != QNetworkReply::NoError) {
			QFile::remove(partPath);
			state.progress = -1.;
			return;
		}
		const auto digest = QString::fromLatin1(hasher->result().toHex());
		if (!state.assetDigest.isEmpty() && digest != state.assetDigest) {
			QFile::remove(partPath);
			state.progress = -1.;
			return;
		}
		QFile::remove(finalPath);
		if (!QFile::rename(partPath, finalPath)) {
			QFile::remove(partPath);
			state.progress = -1.;
			return;
		}
		state.downloaded = finalPath;
		state.progress = 1.;
		if (state.installAfterDownload) {
			RunInstaller(finalPath);
		}
	});
}

void Apply(const QJsonObject &object, Fn<void(CheckResult)> done) {
	const auto tag = object.value(u"tag_name"_q).toString();
	if (tag.isEmpty() || object.value(u"draft"_q).toBool()) {
		if (done) {
			done(CheckResult::Failed);
		}
		return;
	}
	auto &state = Instance();
	if (state.version != tag) {
		state.downloaded = QString();
		state.progress = -1.;
	}
	state.version = tag;
	state.notes = object.value(u"body"_q).toString();
	state.published = QDateTime::fromString(
		object.value(u"published_at"_q).toString(),
		Qt::ISODate).toLocalTime();
	state.prerelease = object.value(u"prerelease"_q).toBool();
	const auto page = object.value(u"html_url"_q).toString();
	state.url = page.startsWith(
		u"https://github.com/mawwki/MawGram/"_q)
		? page
		: QString();

	QString setupUrl, setupName, setupDigest;
	QString portableUrl, portableName, portableDigest;
	for (const auto &asset : object.value(u"assets"_q).toArray()) {
		const auto info = asset.toObject();
		const auto name = info.value(u"name"_q).toString();
		const auto url = info.value(u"browser_download_url"_q).toString();
		const auto digest = info.value(u"digest"_q).toString();
		if (name.contains('/') || name.contains('\\')
			|| !url.startsWith(
				u"https://github.com/mawwki/MawGram/releases/download/"_q)) {
			continue;
		}
		const auto sha = digest.startsWith(u"sha256:"_q)
			? digest.mid(7).toLower()
			: QString();
		if (setupUrl.isEmpty()
			&& name.startsWith(u"MawGram-setup-x64"_q, Qt::CaseInsensitive)
			&& name.endsWith(u".exe"_q, Qt::CaseInsensitive)) {
			setupName = name;
			setupUrl = url;
			setupDigest = sha;
		} else if (portableUrl.isEmpty()
			&& name.endsWith(u".zip"_q, Qt::CaseInsensitive)
			&& (name.contains(u"portable"_q, Qt::CaseInsensitive)
				|| name.startsWith(u"MawGram"_q, Qt::CaseInsensitive))) {
			portableName = name;
			portableUrl = url;
			portableDigest = sha;
		}
	}

	const auto preferInstaller = HasUninstaller();
	if (preferInstaller && !setupUrl.isEmpty()) {
		state.assetName = setupName;
		state.assetUrl = setupUrl;
		state.assetDigest = setupDigest;
		state.assetIsPortable = false;
	} else if (!portableUrl.isEmpty()) {
		state.assetName = portableName;
		state.assetUrl = portableUrl;
		state.assetDigest = portableDigest;
		state.assetIsPortable = true;
	} else if (!setupUrl.isEmpty()) {
		state.assetName = setupName;
		state.assetUrl = setupUrl;
		state.assetDigest = setupDigest;
		state.assetIsPortable = false;
	} else {
		state.assetName = QString();
		state.assetUrl = QString();
		state.assetDigest = QString();
		state.assetIsPortable = false;
	}

	const auto installedTag = Extera::String(u"maw_installed_tag"_q);
	const auto parsedTag = Parse(tag);
	state.newer = (installedTag != tag)
		&& (parsedTag > Current())
		&& (installedTag.isEmpty() || parsedTag > Parse(installedTag));
	state.available = state.newer
		&& (Extera::String(u"exd_update_skip"_q) != tag);
	if (state.available.current()) {
		const auto mode = Extera::Int(u"auto_update"_q);
		if (mode == 0 || mode == 1) {
			Download(mode == 0);
		}
	}
	if (done) {
		done(state.newer ? CheckResult::Available : CheckResult::Latest);
	}
}

void Check(Fn<void(CheckResult)> done = nullptr) {
	auto &state = Instance();
	if (!state.manager) {
		state.manager = new QNetworkAccessManager(qApp);
	}
	const auto beta = Extera::Bool(u"exd_update_beta"_q);
	auto request = QNetworkRequest(QUrl(beta
		? u"https://api.github.com/repos/mawwki/MawGram/releases?per_page=10"_q
		: u"https://api.github.com/repos/mawwki/MawGram/releases/latest"_q));
	request.setRawHeader("Accept", "application/vnd.github+json");
	request.setRawHeader("User-Agent", "MawGram");
	const auto reply = state.manager->get(request);
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError) {
			if (done) {
				done(CheckResult::Failed);
			}
			return;
		}
		const auto document = QJsonDocument::fromJson(reply->readAll());
		if (!beta) {
			Apply(document.object(), done);
			return;
		}
		for (const auto &item : document.array()) {
			const auto object = item.toObject();
			if (!object.value(u"draft"_q).toBool()) {
				Apply(object, done);
				return;
			}
		}
		if (done) {
			done(CheckResult::Failed);
		}
	});
}

} // namespace

void Start() {
	auto &state = Instance();
	if (state.timer) {
		return;
	}
	state.timer = std::make_unique<base::Timer>([] {
		Check();
		Instance().timer->callOnce(kCheckInterval);
	});
	state.timer->callOnce(kFirstCheckDelay);
}

void CheckNow(Fn<void(CheckResult)> done) {
	Check(std::move(done));
}

int Build() {
	return kExteraBuild;
}

int BaseVersion() {
	return kExteraBaseNumber;
}

QString VersionText() {
	return QString::fromLatin1(kExteraBase)
		+ QString::fromLatin1(kExteraSuffix);
}

rpl::producer<bool> AvailableValue() {
	return Instance().available.value();
}

QString AvailableVersion() {
	return Instance().version;
}

void Install() {
	auto &state = Instance();
	if (!state.assetUrl.isEmpty()) {
		Download(true);
	} else {
		OpenRelease();
	}
}

Release LatestRelease() {
	const auto &state = Instance();
	return {
		.version = state.version,
		.notes = state.notes,
		.published = state.published,
		.prerelease = state.prerelease,
		.newer = state.newer,
		.installable = !state.assetUrl.isEmpty(),
	};
}

rpl::producer<float64> ProgressValue() {
	return Instance().progress.value();
}

void Skip() {
	auto &state = Instance();
	Extera::Config::Instance().setString(u"exd_update_skip"_q, state.version);
	state.available = false;
}

void OpenAllReleases() {
	UrlClickHandler::Open(u"https://github.com/mawwki/MawGram/releases"_q);
}

void OpenRelease() {
	const auto &url = Instance().url;
	UrlClickHandler::Open(url.isEmpty()
		? u"https://github.com/mawwki/MawGram/releases/latest"_q
		: url);
}

} // namespace Extera::Update
