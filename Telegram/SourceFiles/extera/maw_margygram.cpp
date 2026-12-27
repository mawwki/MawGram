#include "extera/maw_margygram.h"
#include "extera/maw_external_supporters.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "extera/extera_config.h"
#include "extera/maw_glass.h"
#include "extera/maw_optimization.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtWidgets/QFileDialog>

#include <QtCore/QDate>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <cmath>

namespace Maw::Margy {
namespace {

constexpr auto kBadgesUrl = "https://margy.narez.xyz/api/gram/badges";
constexpr auto kProfileBaseUrl = "https://margy.narez.xyz/api/gram/";
constexpr auto kBannerBaseUrl = "https://margy.narez.xyz/api/gram/banner/";
constexpr auto kOtherGramBaseUrl = "https://othergram-backend.othergram.workers.dev/v1/profiles?ids=";

constexpr auto kBadgesRefreshMs = 30 * 60 * 1000;
constexpr auto kExternalSupportersRefreshMs = 60 * 60 * 1000;
constexpr auto kOtherGramBatch = 100;
constexpr auto kOtherGramFreshMs = 30LL * 60 * 1000;
constexpr auto kOtherGramFirstBackoffMs = 60LL * 1000;
constexpr auto kOtherGramMaxBackoffMs = 30LL * 60 * 1000;
constexpr auto kProfileFreshMs = 10LL * 60 * 1000;
constexpr auto kMaxResponseBytes = 8 * 1024 * 1024;
constexpr auto kMinStreakDays = 3;

// MargeletMarkup constants (exact match with MargeletMarkup.java)
constexpr auto kMarkOpen = QChar(0x2060);
constexpr auto kMarkClose = QChar(0x2061);
constexpr auto kMarkTrit = QChar(0x2062);
constexpr auto kTritBase = 3;
constexpr auto kKindTrits = 2;
constexpr auto kValueTrits = 3;
constexpr auto kMarkLen = 1 + kKindTrits + kValueTrits; // 6
constexpr auto kLenTrits = 5;
constexpr auto kByteTrits = 6;

constexpr auto kKindSize = 0;
constexpr auto kKindDim = 1;
constexpr auto kKindRainbow = 2;
constexpr auto kKindButton = 3;
constexpr auto kKindEmoji = 4;
constexpr auto kKindOutline = 5;

struct PeerPrefs {
	QStringList order;
	QStringList hidden;
};

struct RawBadge {
	qint64 peerId = 0;
	Badge badge;
};

struct ProfileCacheEntry {
	ProfileInfo info;
	qint64 fetchedAtMs = 0;
	bool fetching = false;
};

struct OtherGramCacheEntry {
	std::vector<Badge> badges;
	qint64 fetchedAtMs = 0;
};

struct StreakEntry {
	int runStart = 0;
	int runEnd = 0;
	// day -> bitmask (1 = me, 2 = them)
	base::flat_map<int, int> days;
};

struct State {
	bool started = false;
	bool fetchingBadges = false;
	ExternalSupporters::Fetcher externalSupporters;
	rpl::lifetime externalSupportersLifetime;
	std::vector<RawBadge> margyBadges;
	base::flat_map<qint64, PeerPrefs> margyPrefs;

	base::flat_map<uint64, OtherGramCacheEntry> otherGramCache;
	base::flat_set<uint64> otherGramAsked;
	std::vector<uint64> otherGramPending;
	bool otherGramFlushPosted = false;
	qint64 otherGramBackoffMs = 0;
	qint64 otherGramRetryAtMs = 0;

	base::flat_map<uint64, ProfileCacheEntry> profiles;
	base::flat_map<uint64, StreakEntry> streaks;
	bool streaksDirty = false;
	bool streaksSavePosted = false;

	rpl::event_stream<> badgesChanges;
	rpl::event_stream<uint64> profileChanges;
};

State &Data() {
	static auto instance = State();
	return instance;
}

[[nodiscard]] QString BadgesCachePath() {
	return cWorkingDir() + u"tdata/maw_margy_badges.json"_q;
}

[[nodiscard]] QString BannersCacheDir() {
	return cWorkingDir() + u"tdata/maw_margy_banners/"_q;
}

[[nodiscard]] QString StreaksCachePath() {
	return cWorkingDir() + u"tdata/maw_margy_streaks.json"_q;
}

[[nodiscard]] qint64 NowMs() {
	return QDateTime::currentMSecsSinceEpoch();
}

[[nodiscard]] int TodayKey() {
	return int(QDate::currentDate().toJulianDay());
}

[[nodiscard]] int DayKeyFromUnix(int unixDate) {
	return int(QDateTime::fromSecsSinceEpoch(unixDate).date().toJulianDay());
}

[[nodiscard]] QColor ParseHexColor(const QString &value) {
	auto hex = value.trimmed();
	if (hex.startsWith('#')) {
		hex = hex.mid(1);
	}
	bool ok = false;
	const auto parsed = hex.toULong(&ok, 16);
	if (!ok || hex.isEmpty()) {
		return QColor(0x8D, 0xD1, 0xB0);
	}
	if (hex.size() <= 6) {
		return QColor(
			int((parsed >> 16) & 0xFF),
			int((parsed >> 8) & 0xFF),
			int(parsed & 0xFF),
			255);
	}
	return QColor(
		int((parsed >> 16) & 0xFF),
		int((parsed >> 8) & 0xFF),
		int(parsed & 0xFF),
		int((parsed >> 24) & 0xFF));
}

[[nodiscard]] QString LocalizedField(
		const QJsonObject &obj,
		const QString &base) {
	const auto ru = obj.value(base + u"_ru"_q).toString();
	if (!ru.isEmpty()) {
		return ru;
	}
	return obj.value(base).toString();
}

[[nodiscard]] qint64 MargyPeerIdFromId(PeerId id) {
	if (peerIsUser(id)) {
		return qint64(peerToUser(id).bare);
	} else if (peerIsChat(id)) {
		return -qint64(peerToChat(id).bare);
	} else if (peerIsChannel(id)) {
		return -qint64(peerToChannel(id).bare);
	}
	return 0;
}

[[nodiscard]] qint64 MargyPeerId(not_null<PeerData*> peer) {
	return MargyPeerIdFromId(peer->id);
}

[[nodiscard]] const QPainterPath &MargyPlanePath() {
	static const auto path = [] {
		// Exact path from MargyGram res/margelet_badge.xml:
		// M480-252 207-128q-9.75 5-18.37 2.5Q180-128 174-133.89
		// q-6-5.88-8.5-14.71-2.5-8.83 2.5-18.4l285-650
		// q3.65-9 11.3-13.5 7.66-4.5 15.68-4.5t15.69 4.5
		// Q503.35-826 507-817l285 650q5 9.57 2.5 18.4
		// -2.5 8.83-8.5 14.71-6 5.89-14.62 8.39-8.63 2.5-18.38-2.5L480-252Z
		QPainterPath p;
		p.moveTo(480.0, -252.0);
		p.lineTo(207.0, -128.0);
		p.quadTo(197.25, -123.0, 188.63, -125.5);
		p.quadTo(180.0, -128.0, 174.0, -133.89);
		p.quadTo(168.0, -139.77, 165.5, -148.6);
		p.quadTo(163.0, -157.43, 168.0, -167.0);
		p.lineTo(453.0, -817.0);
		p.quadTo(456.65, -826.0, 464.3, -830.5);
		p.quadTo(471.96, -835.0, 479.98, -835.0);
		// smooth quadratic t15.69, 4.5 -> reflected ctrl (488.0, -835.0), end (495.67, -830.5)
		p.quadTo(488.0, -835.0, 495.67, -830.5);
		p.quadTo(503.35, -826.0, 507.0, -817.0);
		p.lineTo(792.0, -167.0);
		p.quadTo(797.0, -157.43, 794.5, -148.6);
		p.quadTo(792.0, -139.77, 786.0, -133.89);
		p.quadTo(780.0, -128.0, 771.38, -125.5);
		p.quadTo(762.75, -123.0, 753.0, -128.0);
		p.lineTo(480.0, -252.0);
		p.closeSubpath();
		return p;
	}();
	return path;
}

std::vector<RawBadge> BuiltInBadges() {
	return {
		{
			7826361017LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"creator"_q,
				.title = u"Создатель Margy Gram"_q,
				.about = u"Сделал форк Margy Gram."_q,
				.color = QColor(0x8D, 0xD1, 0xB0),
				.url = u"https://t.me/narezanyinf"_q,
			},
		},
		{
			8675724972LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"friend"_q,
				.title = u"Лучший друг"_q,
				.about = u"Лучший друг создателя Margy Gram."_q,
				.color = QColor(0xB7, 0xA8, 0xE0),
				.url = u"https://t.me/mizoginichka_y"_q,
			},
		},
		{
			-4426743212LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"channel"_q,
				.title = u"Официальный канал"_q,
				.about = u"Собственный канал Margy Gram."_q,
				.color = QColor(0x8D, 0xD1, 0xB0),
				.url = u"https://t.me/margygram"_q,
			},
		},
		{
			-3911744475LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"margyt"_q,
				.title = u"Канал MargyT"_q,
				.about = u"Официальный канал MargyT."_q,
				.color = QColor(0x8D, 0xD1, 0xB0),
				.url = u"https://t.me/margytiktok"_q,
			},
		},
		{
			-4436273526LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"forum"_q,
				.title = u"Официальный форум"_q,
				.about = u"Собственный чат Margy Gram."_q,
				.color = QColor(0x8D, 0xD1, 0xB0),
				.url = u"https://t.me/margeletforum"_q,
			},
		},
		{
			7826361017LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"cat"_q,
				.title = u"Кот в Margy Gram"_q,
				.about = u"Его кот побывал в пасхалке Margy Gram."_q,
				.color = QColor(0xEB, 0xC8, 0x5C),
			},
		},
		{
			6092720414LL,
			Badge{
				.source = BadgeSource::MargyGram,
				.id = u"cat"_q,
				.title = u"Кот в Margy Gram"_q,
				.about = u"Его кот побывал в пасхалке Margy Gram."_q,
				.color = QColor(0xEB, 0xC8, 0x5C),
			},
		},
	};
}

bool ApplyBadgesJson(const QByteArray &bytes) {
	const auto doc = QJsonDocument::fromJson(bytes);
	if (!doc.isArray()) {
		return false;
	}
	const auto arr = doc.array();
	auto badges = std::vector<RawBadge>();
	auto prefs = base::flat_map<qint64, PeerPrefs>();
	for (const auto &value : arr) {
		if (!value.isObject()) {
			continue;
		}
		const auto obj = value.toObject();
		if (obj.contains(u"prefs"_q)) {
			const auto pid = qint64(obj.value(u"prefs"_q).toDouble());
			auto p = PeerPrefs();
			for (const auto &v : obj.value(u"order"_q).toArray()) {
				p.order.push_back(v.toString());
			}
			for (const auto &v : obj.value(u"hidden"_q).toArray()) {
				p.hidden.push_back(v.toString());
			}
			prefs[pid] = std::move(p);
			continue;
		}
		if (!obj.contains(u"peer"_q)) {
			continue;
		}
		const auto pid = qint64(obj.value(u"peer"_q).toDouble());
		auto id = obj.value(u"id"_q).toString();
		if (id.isEmpty()) {
			if (obj.value(u"kind"_q).toString() == u"supporter"_q) {
				id = u"supporter"_q;
			} else {
				id = obj.value(u"title"_q).toString().toLower().replace(' ', '_');
			}
		}
		badges.push_back(RawBadge{
			.peerId = pid,
			.badge = Badge{
				.source = BadgeSource::MargyGram,
				.id = std::move(id),
				.title = LocalizedField(obj, u"title"_q),
				.about = LocalizedField(obj, u"about"_q),
				.color = ParseHexColor(obj.value(u"color"_q).toString()),
				.url = obj.value(u"url"_q).toString(),
			},
		});
	}
	if (badges.empty()) {
		return false;
	}
	auto &state = Data();
	state.margyBadges = std::move(badges);
	state.margyPrefs = std::move(prefs);
	state.badgesChanges.fire({});
	return true;
}

void FlushOtherGram();

void AskOtherGram(uint64 userId) {
	if (!userId || !OtherGramBadgesEnabled()) {
		return;
	}
	auto &state = Data();
	if (state.otherGramAsked.contains(userId)) {
		return;
	}
	state.otherGramAsked.emplace(userId);
	state.otherGramPending.push_back(userId);
	if (state.otherGramFlushPosted) {
		return;
	}
	state.otherGramFlushPosted = true;
	const auto wait = std::max(qint64(400), state.otherGramRetryAtMs - NowMs());
	QTimer::singleShot(int(std::min<qint64>(wait, 60000)), [] {
		FlushOtherGram();
	});
}

void FetchOtherGramChunk(std::vector<uint64> ids) {
	if (ids.empty()) {
		return;
	}
	auto list = QStringList();
	list.reserve(int(ids.size()));
	for (const auto id : ids) {
		list.push_back(QString::number(id));
	}
	auto req = QNetworkRequest(
		QUrl(QString::fromLatin1(kOtherGramBaseUrl) + list.join(',')));
	req.setRawHeader("Accept", "application/json");
	req.setRawHeader("User-Agent", "MawGram/MargyCompat");
	const auto reply = Extera::SharedNetworkManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, [reply, ids = std::move(ids)] {
		reply->deleteLater();
		auto &state = Data();
		if (reply->error() != QNetworkReply::NoError
			|| reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
			for (const auto id : ids) {
				state.otherGramAsked.remove(id);
			}
			state.otherGramBackoffMs = state.otherGramBackoffMs
				? std::min(kOtherGramMaxBackoffMs, state.otherGramBackoffMs * 2)
				: kOtherGramFirstBackoffMs;
			state.otherGramRetryAtMs = NowMs() + state.otherGramBackoffMs;
			return;
		}
		state.otherGramBackoffMs = 0;
		const auto bytes = reply->read(1 << 20);
		const auto doc = QJsonDocument::fromJson(bytes);
		const auto users = doc.object().value(u"users"_q).toObject();
		const auto now = NowMs();
		auto changed = false;
		for (const auto id : ids) {
			const auto userObj = users.value(QString::number(id)).toObject();
			const auto arr = userObj.value(u"badges"_q).toArray();
			auto badges = std::vector<Badge>();
			for (int i = 0; i < arr.size(); ++i) {
				const auto b = arr[i].toObject();
				if (b.isEmpty()) {
					continue;
				}
				const auto label = b.value(u"label"_q).toString();
				const auto title = !label.isEmpty()
					? label
					: b.value(u"title"_q).toString(u"OtherGram"_q);
				const auto colorInt = b.value(u"color"_q).toInt(0x8DD1B0);
				badges.push_back(Badge{
					.source = BadgeSource::OtherGram,
					.id = u"og_"_q + b.value(u"id"_q).toString(QString::number(i)),
					.title = title,
					.about = b.value(u"description"_q).toString(),
					.color = QColor(
						(colorInt >> 16) & 0xFF,
						(colorInt >> 8) & 0xFF,
						colorInt & 0xFF,
						255),
					.isCross = (b.value(u"icon"_q).toString() == u"cross"_q),
					.isRainbow = (b.value(u"style"_q).toString() == u"rainbow"_q),
				});
			}
			const auto it = state.otherGramCache.find(id);
			if (it == end(state.otherGramCache)) {
				if (!badges.empty()) {
					changed = true;
				}
			} else if (it->second.badges.size() != badges.size()) {
				changed = true;
			}
			state.otherGramCache[id] = OtherGramCacheEntry{
				.badges = std::move(badges),
				.fetchedAtMs = now,
			};
			state.otherGramAsked.remove(id);
		}
		if (changed) {
			state.badgesChanges.fire({});
		}
	});
}

void FlushOtherGram() {
	auto &state = Data();
	state.otherGramFlushPosted = false;
	if (state.otherGramPending.empty()) {
		return;
	}
	auto all = std::move(state.otherGramPending);
	state.otherGramPending.clear();
	for (size_t i = 0; i < all.size(); i += kOtherGramBatch) {
		const auto endIdx = std::min(all.size(), i + kOtherGramBatch);
		auto chunk = std::vector<uint64>(all.begin() + i, all.begin() + endIdx);
		FetchOtherGramChunk(std::move(chunk));
	}
}

[[nodiscard]] bool IsTrit(QChar c) {
	return c.unicode() >= kMarkTrit.unicode()
		&& c.unicode() < kMarkTrit.unicode() + kTritBase;
}

[[nodiscard]] bool AllTrits(const QString &s, int at, int count) {
	if (at < 0 || at + count > s.size()) {
		return false;
	}
	for (int i = 0; i < count; ++i) {
		if (!IsTrit(s[at + i])) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] int ReadTrits(const QString &s, int at, int count) {
	int value = 0;
	int mul = 1;
	for (int i = 0; i < count; ++i) {
		value += (s[at + i].unicode() - kMarkTrit.unicode()) * mul;
		mul *= kTritBase;
	}
	return value;
}

[[nodiscard]] bool KindHasPayload(int kind) {
	return kind == kKindButton || kind == kKindEmoji;
}

[[nodiscard]] QString NormalizeLink(const QString &written) {
	const auto text = written.trimmed();
	if (text.isEmpty()) {
		return QString();
	}
	const auto lower = text.toLower();
	if (lower.startsWith(u"http://"_q) || lower.startsWith(u"https://"_q)) {
		return text;
	}
	if (lower.startsWith(u"t.me/"_q) || lower.startsWith(u"telegram.me/"_q)) {
		return u"https://"_q + text;
	}
	return u"https://t.me/"_q + (text.startsWith('@') ? text.mid(1) : text);
}

[[nodiscard]] bool IsKindEnabled(int kind) {
	switch (kind) {
	case kKindSize: return MarkupSizeEnabled();
	case kKindDim: return MarkupDimEnabled();
	case kKindRainbow: return MarkupRainbowEnabled();
	case kKindButton: return MarkupButtonEnabled();
	case kKindEmoji: return MarkupEmojiEnabled();
	case kKindOutline: return MarkupOutlineEnabled();
	default: return false;
	}
}

void LoadStreaks() {
	QFile f(StreaksCachePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	auto &streaks = Data().streaks;
	for (auto it = root.begin(); it != root.end(); ++it) {
		bool ok = false;
		const auto pid = it.key().toULongLong(&ok);
		if (!ok || !it.value().isObject()) {
			continue;
		}
		const auto obj = it.value().toObject();
		StreakEntry e;
		e.runStart = obj.value(u"s"_q).toInt();
		e.runEnd = obj.value(u"e"_q).toInt();
		const auto arr = obj.value(u"d"_q).toArray();
		for (int i = 0; i + 1 < arr.size(); i += 2) {
			e.days[arr[i].toInt()] = arr[i + 1].toInt();
		}
		streaks[pid] = std::move(e);
	}
}

void SaveStreaks() {
	auto &state = Data();
	state.streaksSavePosted = false;
	if (!state.streaksDirty) {
		return;
	}
	state.streaksDirty = false;
	QJsonObject root;
	for (const auto &[pid, e] : state.streaks) {
		QJsonObject obj;
		obj[u"s"_q] = e.runStart;
		obj[u"e"_q] = e.runEnd;
		QJsonArray arr;
		for (const auto &[d, mask] : e.days) {
			arr.push_back(d);
			arr.push_back(mask);
		}
		obj[u"d"_q] = arr;
		root[QString::number(pid)] = obj;
	}
	QSaveFile f(StreaksCachePath());
	if (f.open(QIODevice::WriteOnly)) {
		f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
		f.commit();
	}
}

void ScheduleSaveStreaks() {
	auto &state = Data();
	state.streaksDirty = true;
	if (state.streaksSavePosted) {
		return;
	}
	state.streaksSavePosted = true;
	QTimer::singleShot(5000, [] {
		SaveStreaks();
	});
}

void DownloadBannerImage(uint64 userId, qint64 version) {
	if (!userId || version <= 0) {
		return;
	}
	auto &entry = Data().profiles[userId];
	if (entry.info.bannerLoading) {
		return;
	}
	const auto dir = BannersCacheDir();
	QDir().mkpath(dir);
	const auto path = dir + u"%1_%2.jpg"_q.arg(userId).arg(version);
	if (QFile::exists(path)) {
		auto img = QImage(path);
		if (!img.isNull()) {
			entry.info.bannerImage = std::move(img);
			entry.info.bannerLoading = false;
			entry.info.bannerFailed = false;
			Data().profileChanges.fire_copy(userId);
			return;
		}
	}
	entry.info.bannerLoading = true;
	auto req = QNetworkRequest(QUrl(
		QString::fromLatin1(kBannerBaseUrl)
		+ u"%1?v=%2"_q.arg(userId).arg(version)));
	req.setRawHeader("User-Agent", "MawGram/MargyCompat");
	const auto reply = Extera::SharedNetworkManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, [reply, userId, version, path] {
		reply->deleteLater();
		auto &e = Data().profiles[userId];
		if (e.info.bannerVersion != version) {
			e.info.bannerLoading = false;
			return;
		}
		if (reply->error() != QNetworkReply::NoError
			|| reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
			e.info.bannerLoading = false;
			e.info.bannerFailed = true;
			return;
		}
		const auto bytes = reply->read(kMaxResponseBytes);
		QImage img;
		img.loadFromData(bytes);
		e.info.bannerLoading = false;
		if (img.isNull()) {
			e.info.bannerFailed = true;
			return;
		}
		QSaveFile f(path);
		if (f.open(QIODevice::WriteOnly)) {
			f.write(bytes);
			f.commit();
		}
		e.info.bannerImage = std::move(img);
		e.info.bannerFailed = false;
		Data().profileChanges.fire_copy(userId);
	});
}

} // namespace

// Per-element settings
bool BadgesEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_badges"_q);
}
bool OtherGramBadgesEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_othergram_badges"_q);
}
bool MarkupEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_markup"_q);
}
bool MarkupSizeEnabled() {
	return MarkupEnabled();
}
bool MarkupDimEnabled() {
	return MarkupEnabled();
}
bool MarkupRainbowEnabled() {
	return MarkupEnabled();
}
bool MarkupButtonEnabled() {
	return MarkupEnabled();
}
bool MarkupEmojiEnabled() {
	return MarkupEnabled();
}
bool MarkupOutlineEnabled() {
	return MarkupEnabled();
}
bool ProfileBannersEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_profile_banners"_q);
}
bool ChatListBannersEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_chatlist_banners"_q);
}
bool ProfileGradientsEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_profile_gradients"_q);
}
bool StreaksEnabled() {
	return Extera::Config::Instance().boolValue(u"margy_streaks"_q);
}

void Start() {
	auto &state = Data();
	if (state.started) {
		return;
	}
	state.started = true;
	state.margyBadges = BuiltInBadges();

	QFile f(BadgesCachePath());
	if (f.open(QIODevice::ReadOnly)) {
		ApplyBadgesJson(f.readAll());
	}
	LoadStreaks();
	RefreshBadges(true);

	const auto timer = new QTimer(qApp);
	QObject::connect(timer, &QTimer::timeout, [] {
		RefreshBadges(false);
	});
	timer->start(kBadgesRefreshMs);

	const auto externalTimer = new QTimer(qApp);
	const auto externalChanged = [] {
		Data().badgesChanges.fire({});
	};
	QObject::connect(externalTimer, &QTimer::timeout, [=] {
		Data().externalSupporters.refresh(
			Extera::SharedNetworkManager(), externalChanged);
	});
	Extera::Config::Instance().boolChanges(u"external_supporter_badges"_q)
		| rpl::on_next([=](bool enabled) {
			Data().externalSupporters.setEnabled(
				enabled,
				Extera::SharedNetworkManager(),
				externalChanged);
			if (enabled) {
				externalTimer->start(kExternalSupportersRefreshMs);
			} else {
				externalTimer->stop();
			}
		}, state.externalSupportersLifetime);
}

void RefreshBadges(bool force) {
	auto &state = Data();
	if (state.fetchingBadges && !force) {
		return;
	}
	state.fetchingBadges = true;
	auto req = QNetworkRequest(QUrl(QString::fromLatin1(kBadgesUrl)));
	req.setRawHeader("Accept", "application/json");
	req.setRawHeader("User-Agent", "MawGram/MargyCompat");
	const auto reply = Extera::SharedNetworkManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, [reply] {
		reply->deleteLater();
		Data().fetchingBadges = false;
		if (reply->error() != QNetworkReply::NoError
			|| reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
			return;
		}
		const auto bytes = reply->read(1 << 20);
		if (ApplyBadgesJson(bytes)) {
			QSaveFile f(BadgesCachePath());
			if (f.open(QIODevice::WriteOnly)) {
				f.write(bytes);
				f.commit();
			}
		}
	});
}

rpl::producer<> BadgesChanges() {
	return Data().badgesChanges.events();
}

rpl::producer<uint64> ProfileChanges() {
	return Data().profileChanges.events();
}

std::vector<Badge> BadgesForPeerId(PeerId peerId) {
	auto result = std::vector<Badge>();
	const auto mpid = MargyPeerIdFromId(peerId);
	if (!mpid) {
		return result;
	}
	auto &state = Data();
	const auto prefsIt = state.margyPrefs.find(mpid);
	const auto *prefs = (prefsIt != end(state.margyPrefs))
		? &prefsIt->second
		: nullptr;
	const auto isHidden = [&](const QString &id) {
		return prefs && prefs->hidden.contains(id);
	};

	if (BadgesEnabled()) {
		const auto &list = state.margyBadges.empty()
			? BuiltInBadges()
			: state.margyBadges;
		auto found = std::vector<Badge>();
		for (const auto &raw : list) {
			if (raw.peerId != mpid) {
				continue;
			}
			const auto dup = std::any_of(
				begin(found),
				end(found),
				[&](const Badge &b) { return b.id == raw.badge.id; });
			if (!dup && !isHidden(raw.badge.id)) {
				found.push_back(raw.badge);
			}
		}
		if (prefs && !prefs->order.isEmpty()) {
			std::stable_sort(
				begin(found),
				end(found),
				[&](const Badge &a, const Badge &b) {
					auto ia = prefs->order.indexOf(a.id);
					auto ib = prefs->order.indexOf(b.id);
					if (ia < 0) ia = 9999;
					if (ib < 0) ib = 9999;
					return ia < ib;
				});
		}
		for (auto &b : found) {
			result.push_back(std::move(b));
		}
	}

	if (OtherGramBadgesEnabled() && peerIsUser(peerId)) {
		const auto uid = peerToUser(peerId).bare;
		const auto it = state.otherGramCache.find(uid);
		if (it == end(state.otherGramCache)
			|| (NowMs() - it->second.fetchedAtMs > kOtherGramFreshMs)) {
			AskOtherGram(uid);
		}
		if (it != end(state.otherGramCache)) {
			for (const auto &b : it->second.badges) {
				if (!isHidden(b.id)) {
					result.push_back(b);
				}
			}
		}
	}

	// External supporters use the existing secondary client-badge slot.
	// Keep MargyGram/OtherGram priority and do not change MawGram own badges.
	if (Extera::Bool(u"external_supporter_badges"_q)) {
		const auto &lists = state.externalSupporters.lists();
		const auto supporter = peerIsUser(peerId)
			? lists.users.contains(peerToUser(peerId).bare)
			: peerIsChannel(peerId)
			? lists.channels.contains(peerToChannel(peerId).bare)
			: false;
		if (supporter) {
			result.push_back(Badge{
				.source = BadgeSource::AyuExtera,
				.id = u"ayu-extera-supporter"_q,
				.title = tr::lng_maw_external_supporter_badges(tr::now),
				.about = tr::lng_maw_external_supporter_about(tr::now),
			});
		}
	}

	return result;
}

std::vector<Badge> BadgesFor(not_null<PeerData*> peer) {
	return BadgesForPeerId(peer->id);
}

std::optional<Badge> PrimaryBadgeForPeerId(PeerId peerId) {
	const auto all = BadgesForPeerId(peerId);
	if (all.empty()) {
		return std::nullopt;
	}
	return all.front();
}

std::optional<Badge> PrimaryBadgeFor(not_null<PeerData*> peer) {
	return PrimaryBadgeForPeerId(peer->id);
}

bool HasBadge(not_null<PeerData*> peer) {
	return PrimaryBadgeFor(peer).has_value();
}

void PaintBadge(
		QPainter &p,
		const QRectF &rect,
		const Badge &badge,
		const QColor &foreground) {
	if (rect.isEmpty()) {
		return;
	}
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);

	if (badge.source == BadgeSource::AyuExtera) {
		ExternalSupporters::PaintArrow(p, rect, foreground.isValid()
			? foreground
			: st::windowActiveTextFg->c);
	} else if (badge.source == BadgeSource::OtherGram) {
		// OtherGram look: circle (solid or rainbow) with white check/cross
		p.setPen(Qt::NoPen);
		if (badge.isRainbow) {
			auto grad = QLinearGradient(rect.topLeft(), rect.bottomRight());
			grad.setColorAt(0.0, QColor(0xFF, 0x6B, 0x6B));
			grad.setColorAt(0.25, QColor(0xFF, 0xD9, 0x3D));
			grad.setColorAt(0.5, QColor(0x6B, 0xCB, 0x77));
			grad.setColorAt(0.75, QColor(0x4D, 0x96, 0xFF));
			grad.setColorAt(1.0, QColor(0xB1, 0x5C, 0xFF));
			p.setBrush(grad);
		} else {
			p.setBrush(badge.color);
		}
		p.drawEllipse(rect);

		const auto c = rect.center();
		const auto r = std::min(rect.width(), rect.height()) * 0.5;
		const auto u = r * 0.42;
		auto pen = QPen(Qt::white, std::max(1.2, r * 0.24));
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		QPainterPath path;
		if (badge.isCross) {
			path.moveTo(c.x() - u, c.y() - u);
			path.lineTo(c.x() + u, c.y() + u);
			path.moveTo(c.x() + u, c.y() - u);
			path.lineTo(c.x() - u, c.y() + u);
		} else {
			path.moveTo(c.x() - u, c.y() + u * 0.05);
			path.lineTo(c.x() - u * 0.25, c.y() + u * 0.75);
			path.lineTo(c.x() + u, c.y() - u * 0.6);
		}
		p.drawPath(path);
	} else {
		// Exact MargyGram badge from res/margelet_badge.xml:
		// Rounded square (rx = 5/24) in badge.color + two-tone rounded navigation plane
		const auto side = std::min(rect.width(), rect.height());
		const auto box = QRectF(
			rect.center().x() - side * 0.5,
			rect.center().y() - side * 0.5,
			side,
			side);
		const auto rad = side * (5.0 / 24.0);
		p.setPen(Qt::NoPen);
		p.setBrush(badge.color);
		p.drawRoundedRect(box, rad, rad);

		const auto s = side / 24.0;
		p.translate(box.x() + 0.5800 * s, box.y() + 20.7816 * s);
		p.scale(0.023792 * s, 0.018301 * s);

		const auto &plane = MargyPlanePath();
		// Left half (#FFFFFF)
		p.save();
		p.setClipRect(QRectF(0.0, -960.0, 480.0, 960.0));
		p.setBrush(QColor(0xFF, 0xFF, 0xFF));
		p.drawPath(plane);
		p.restore();

		// Right half (#E8EEF8)
		p.save();
		p.setClipRect(QRectF(480.0, -960.0, 480.0, 960.0));
		p.setBrush(QColor(0xE8, 0xEE, 0xF8));
		p.drawPath(plane);
		p.restore();
	}

	p.restore();
}

bool HasMarkup(const QString &text) {
	return text.contains(kMarkOpen);
}

void DecodeMarkup(TextWithEntities &text) {
	if (!HasMarkup(text.text)) {
		return;
	}
	const auto &src = text.text;
	const auto len = src.size();

	struct OpenEntry {
		int kind = 0;
		int value = 0;
		int outStart = 0;
		QByteArray payload;
	};
	struct Run {
		int kind = 0;
		int value = 0;
		int outStart = 0;
		int outEnd = 0;
		QByteArray payload;
	};

	auto out = QString();
	out.reserve(len);
	auto map = std::vector<int>(len + 1, 0);
	auto stack = std::vector<OpenEntry>();
	auto runs = std::vector<Run>();

	for (int i = 0; i < len; ++i) {
		map[i] = out.size();
		const auto c = src[i];
		if (c == kMarkOpen && i + kMarkLen <= len
			&& AllTrits(src, i + 1, kMarkLen - 1)) {
			const auto kind = ReadTrits(src, i + 1, kKindTrits);
			const auto value = ReadTrits(src, i + 1 + kKindTrits, kValueTrits);
			int after = i + kMarkLen;
			QByteArray payload;
			bool valid = true;
			if (KindHasPayload(kind)) {
				if (after + kLenTrits > len || !AllTrits(src, after, kLenTrits)) {
					valid = false;
				} else {
					const auto plen = ReadTrits(src, after, kLenTrits);
					after += kLenTrits;
					if (after + plen * kByteTrits > len
						|| !AllTrits(src, after, plen * kByteTrits)) {
						valid = false;
					} else {
						payload.resize(plen);
						for (int b = 0; b < plen; ++b) {
							payload[b] = char(ReadTrits(
								src,
								after + b * kByteTrits,
								kByteTrits));
						}
						after += plen * kByteTrits;
					}
				}
			}
			if (valid) {
				stack.push_back(OpenEntry{
					.kind = kind,
					.value = value,
					.outStart = int(out.size()),
					.payload = std::move(payload),
				});
				for (int j = i; j < after; ++j) {
					map[j] = out.size();
				}
				i = after - 1;
				continue;
			}
		} else if (c == kMarkClose && !stack.empty()) {
			const auto top = std::move(stack.back());
			stack.pop_back();
			if (out.size() > top.outStart) {
				runs.push_back(Run{
					.kind = top.kind,
					.value = top.value,
					.outStart = top.outStart,
					.outEnd = int(out.size()),
					.payload = top.payload,
				});
			}
			continue;
		} else if (c == kMarkOpen || c == kMarkClose || IsTrit(c)) {
			// Skip stray invisible markers
			continue;
		}
		out.append(c);
	}
	map[len] = out.size();

	// Remap existing Telegram entities to stripped coordinates
	auto entities = EntitiesInText();
	entities.reserve(text.entities.size() + runs.size());
	const auto lenInt = int(len);
	for (const auto &e : text.entities) {
		const auto s = std::clamp(int(e.offset()), 0, lenInt);
		const auto t = std::clamp(int(e.offset() + e.length()), 0, lenInt);
		const auto ns = map[s];
		const auto nt = map[t];
		if (nt > ns) {
			entities.push_back(EntityInText(e.type(), ns, nt - ns, e.data()));
		}
	}

	// Convert decoded MargyGram runs to real renderer entities when enabled.
	// Merge overlapping formatting runs (size + dim + rainbow + outline + button)
	// into non-overlapping combined CustomUrl intervals so combinations work!
	std::vector<const Run*> fmtRuns;
	std::vector<int> cuts;
	for (const auto &run : runs) {
		if (!IsKindEnabled(run.kind)) {
			continue;
		}
		const auto runLen = run.outEnd - run.outStart;
		if (runLen <= 0) {
			continue;
		}
		if (run.kind == kKindEmoji) {
			const auto docIdStr = QString::fromUtf8(run.payload).trimmed();
			bool ok = false;
			const auto docId = docIdStr.toULongLong(&ok);
			if (ok && docId) {
				entities.push_back(EntityInText(
					EntityType::CustomEmoji,
					run.outStart,
					runLen,
					QString::number(docId)));
			}
		} else if (run.kind == kKindSize
			|| run.kind == kKindDim
			|| run.kind == kKindRainbow
			|| run.kind == kKindOutline
			|| run.kind == kKindButton) {
			fmtRuns.push_back(&run);
			cuts.push_back(run.outStart);
			cuts.push_back(run.outEnd);
		}
	}
	if (!cuts.empty()) {
		std::sort(cuts.begin(), cuts.end());
		cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
		for (size_t ci = 0; ci + 1 < cuts.size(); ++ci) {
			const auto a = cuts[ci];
			const auto b = cuts[ci + 1];
			if (b <= a) {
				continue;
			}
			int sizeVal = -1;
			int dimVal = -1;
			bool rainbow = false;
			bool outline = false;
			int btnVal = -1;
			QString btnUrl;
			for (const auto *r : fmtRuns) {
				if (r->outStart <= a && r->outEnd >= b) {
					switch (r->kind) {
					case kKindSize: sizeVal = r->value; break;
					case kKindDim: dimVal = r->value; break;
					case kKindRainbow: rainbow = true; break;
					case kKindOutline: outline = true; break;
					case kKindButton: {
						const auto u = NormalizeLink(QString::fromUtf8(r->payload));
						if (!u.isEmpty()) {
							btnVal = r->value;
							btnUrl = u;
						}
					} break;
					default: break;
					}
				}
			}
			if (sizeVal < 0 && dimVal < 0 && !rainbow && !outline && btnVal < 0) {
				continue;
			}
			QStringList params;
			if (btnVal >= 0) {
				params.push_back(u"v=%1"_q.arg(btnVal));
			}
			if (sizeVal >= 0) {
				params.push_back(u"s=%1"_q.arg(sizeVal));
			}
			if (dimVal >= 0) {
				params.push_back(u"d=%1"_q.arg(dimVal));
			}
			if (rainbow) {
				params.push_back(u"r=1"_q);
			}
			if (outline) {
				params.push_back(u"o=1"_q);
			}
			if (btnVal >= 0) {
				params.push_back(u"u=%1"_q.arg(btnUrl));
				entities.push_back(EntityInText(
					EntityType::CustomUrl,
					a,
					b - a,
					u"margybtn://"_q + params.join('&')));
			} else {
				entities.push_back(EntityInText(
					EntityType::CustomUrl,
					a,
					b - a,
					u"margyfmt://"_q + params.join('&')));
			}
		}
	}

	std::stable_sort(
		entities.begin(),
		entities.end(),
		[](const EntityInText &a, const EntityInText &b) {
			return a.offset() < b.offset();
		});
	text.text = std::move(out);
	text.entities = std::move(entities);
}

QString EncodeMarkup(
		int kind,
		int value,
		const QString &innerText,
		const QString &payload) {
	auto out = QString();
	const auto writeTrits = [&](int v, int count) {
		int left = std::max(0, v);
		for (int i = 0; i < count; ++i) {
			out.append(QChar(kMarkTrit.unicode() + (left % kTritBase)));
			left /= kTritBase;
		}
	};
	out.append(kMarkOpen);
	writeTrits(kind, kKindTrits);
	writeTrits(value, kValueTrits);
	if (KindHasPayload(kind)) {
		const auto bytes = payload.toUtf8();
		const auto maxLen = 242; // 3^5 - 1
		const auto len = std::min(int(bytes.size()), maxLen);
		writeTrits(len, kLenTrits);
		for (int i = 0; i < len; ++i) {
			writeTrits(static_cast<unsigned char>(bytes[i]), kByteTrits);
		}
	}
	out.append(innerText);
	out.append(kMarkClose);
	return out;
}

void RequestProfile(uint64 userId) {
	if (!userId) {
		return;
	}
	if (!ProfileBannersEnabled() && !ChatListBannersEnabled() && !ProfileGradientsEnabled()) {
		return;
	}
	auto &state = Data();
	auto &entry = state.profiles[userId];
	if (entry.fetching) {
		return;
	}
	if (entry.fetchedAtMs && (NowMs() - entry.fetchedAtMs < kProfileFreshMs)) {
		if ((ProfileBannersEnabled() || ChatListBannersEnabled())
			&& entry.info.bannerVersion > 0
			&& entry.info.bannerImage.isNull()
			&& !entry.info.bannerLoading
			&& !entry.info.bannerFailed) {
			DownloadBannerImage(userId, entry.info.bannerVersion);
		}
		return;
	}
	entry.fetching = true;
	auto req = QNetworkRequest(QUrl(
		QString::fromLatin1(kProfileBaseUrl) + QString::number(userId)));
	req.setRawHeader("Accept", "application/json");
	req.setRawHeader("User-Agent", "MawGram/MargyCompat");
	const auto reply = Extera::SharedNetworkManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, [reply, userId] {
		reply->deleteLater();
		auto &e = Data().profiles[userId];
		e.fetching = false;
		e.fetchedAtMs = NowMs();
		if (reply->error() != QNetworkReply::NoError
			|| reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
			return;
		}
		const auto doc = QJsonDocument::fromJson(reply->read(64 * 1024));
		if (!doc.isObject()) {
			return;
		}
		const auto obj = doc.object();
		const auto ver = qint64(obj.value(u"banner"_q).toDouble(0));
		const auto gradArr = obj.value(u"gradient"_q).toArray();
		std::optional<std::pair<QColor, QColor>> gradient;
		if (gradArr.size() >= 2) {
			gradient = std::make_pair(
				ParseHexColor(gradArr[0].toString()),
				ParseHexColor(gradArr[1].toString()));
		}
		const auto versionChanged = (e.info.bannerVersion != ver);
		e.info.bannerVersion = ver;
		e.info.gradient = gradient;
		if (versionChanged) {
			e.info.bannerImage = QImage();
			e.info.bannerFailed = false;
		}
		if ((ProfileBannersEnabled() || ChatListBannersEnabled()) && ver > 0 && e.info.bannerImage.isNull()) {
			DownloadBannerImage(userId, ver);
		}
		Data().profileChanges.fire_copy(userId);
	});
}

QImage ProfileBannerFor(uint64 userId) {
	if (!userId || (!ProfileBannersEnabled() && !ChatListBannersEnabled())) {
		return QImage();
	}
	const auto it = Data().profiles.find(userId);
	return (it != end(Data().profiles)) ? it->second.info.bannerImage : QImage();
}

std::optional<std::pair<QColor, QColor>> ProfileGradientFor(uint64 userId) {
	if (!userId || !ProfileGradientsEnabled()) {
		return std::nullopt;
	}
	const auto it = Data().profiles.find(userId);
	return (it != end(Data().profiles))
		? it->second.info.gradient
		: std::nullopt;
}

void PaintProfileBackdrop(
		QPainter &p,
		const QRectF &rect,
		uint64 userId,
		bool requestIfMissing) {
	if (!userId || rect.isEmpty()) {
		return;
	}
	if (requestIfMissing) {
		RequestProfile(userId);
	}
	const auto banner = ProfileBannerFor(userId);
	const auto grad = banner.isNull() ? ProfileGradientFor(userId) : std::nullopt;
	if (banner.isNull() && !grad) {
		return;
	}

	const auto dpr = std::max(1.0, p.device() ? p.device()->devicePixelRatioF() : 1.0);
	const auto pw = std::max(1, int(std::ceil(rect.width() * dpr)));
	const auto ph = std::max(1, int(std::ceil(rect.height() * dpr)));
	const auto bannerKey = banner.isNull() ? qint64(0) : banner.cacheKey();
	const auto g1 = grad ? grad->first.rgba() : QRgb(0);
	const auto g2 = grad ? grad->second.rgba() : QRgb(0);

	struct BackdropCache {
		uint64 userId = 0;
		qint64 bannerKey = 0;
		QRgb g1 = 0;
		QRgb g2 = 0;
		int pw = 0;
		int ph = 0;
		double dpr = 1.0;
		QImage layer;
	};
	static BackdropCache cache;
	if (cache.userId != userId
		|| cache.bannerKey != bannerKey
		|| cache.g1 != g1
		|| cache.g2 != g2
		|| cache.pw != pw
		|| cache.ph != ph
		|| cache.dpr != dpr
		|| cache.layer.isNull()) {
		auto layer = QImage(pw, ph, QImage::Format_ARGB32_Premultiplied);
		layer.setDevicePixelRatio(dpr);
		layer.fill(Qt::transparent);

		{
			QPainter lp(&layer);
			const auto local = QRectF(0, 0, rect.width(), rect.height());
			if (!banner.isNull()) {
				const auto srcSize = banner.size();
				const auto dstAspect = local.width() / std::max(1.0, local.height());
				const auto srcAspect = double(srcSize.width()) / std::max(1, srcSize.height());
				auto srcRect = QRectF(0, 0, srcSize.width(), srcSize.height());
				if (srcAspect > dstAspect) {
					const auto w = srcSize.height() * dstAspect;
					srcRect = QRectF((srcSize.width() - w) * 0.5, 0, w, srcSize.height());
				} else {
					const auto h = srcSize.width() / dstAspect;
					srcRect = QRectF(0, (srcSize.height() - h) * 0.5, srcSize.width(), h);
				}
				lp.setRenderHint(QPainter::SmoothPixmapTransform, true);
				lp.drawImage(local, banner, srcRect);

				// Subtle top scrim for readability of back/menu icons
				auto topScrim = QLinearGradient(0, 0, 0, local.height() * 0.35);
				topScrim.setColorAt(0.0, QColor(0, 0, 0, 70));
				topScrim.setColorAt(1.0, QColor(0, 0, 0, 0));
				lp.fillRect(local, topScrim);
			} else if (grad) {
				auto linear = QLinearGradient(0, local.height(), 0, 0);
				linear.setColorAt(0.0, grad->first);
				linear.setColorAt(1.0, grad->second);
				lp.fillRect(local, linear);
			}

			// Smooth bottom fade-out into transparent so there is NEVER a hard cutoff edge
			lp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
			auto fade = QLinearGradient(0, 0, 0, local.height());
			fade.setColorAt(0.0, QColor(255, 255, 255, 255));
			fade.setColorAt(0.48, QColor(255, 255, 255, 255));
			fade.setColorAt(0.68, QColor(255, 255, 255, 200));
			fade.setColorAt(0.84, QColor(255, 255, 255, 85));
			fade.setColorAt(0.95, QColor(255, 255, 255, 20));
			fade.setColorAt(1.0, QColor(255, 255, 255, 0));
			lp.fillRect(local, fade);
		}
		cache = BackdropCache{
			.userId = userId,
			.bannerKey = bannerKey,
			.g1 = g1,
			.g2 = g2,
			.pw = pw,
			.ph = ph,
			.dpr = dpr,
			.layer = std::move(layer),
		};
	}

	p.drawImage(rect.topLeft(), cache.layer);
}

void RecordStreakMessage(uint64 peerId, int unixDate, bool isOut) {
	if (!peerId || unixDate <= 0) {
		return;
	}
	const auto day = DayKeyFromUnix(unixDate);
	const auto today = TodayKey();
	if (day > today || day < today - 21) {
		return;
	}
	auto &entry = Data().streaks[peerId];
	const auto flag = isOut ? 1 : 2;
	const auto was = entry.days.contains(day) ? entry.days[day] : 0;
	const auto now = was | flag;
	if (now == was) {
		return;
	}
	entry.days[day] = now;
	if (now == 3) {
		if (!entry.runEnd || day > entry.runEnd + 1) {
			entry.runStart = entry.runEnd = day;
		} else if (day == entry.runEnd + 1) {
			entry.runEnd = day;
		} else if (day == entry.runStart - 1) {
			entry.runStart = day;
		}
		while (entry.days.contains(entry.runStart - 1)
			&& entry.days[entry.runStart - 1] == 3) {
			--entry.runStart;
		}
		while (entry.days.contains(entry.runEnd + 1)
			&& entry.days[entry.runEnd + 1] == 3) {
			++entry.runEnd;
		}
	}
	// Prune old days
	for (auto it = entry.days.begin(); it != entry.days.end();) {
		if (it->first < today - 21) {
			it = entry.days.erase(it);
		} else {
			++it;
		}
	}
	ScheduleSaveStreaks();
}

int StreakDays(uint64 peerId) {
	if (!peerId || !StreaksEnabled()) {
		return 0;
	}
	const auto it = Data().streaks.find(peerId);
	if (it == end(Data().streaks)) {
		return 0;
	}
	const auto &e = it->second;
	const auto today = TodayKey();
	if (!e.runEnd || e.runEnd < today - 1 || e.runEnd > today) {
		return 0;
	}
	const auto days = e.runEnd - e.runStart + 1;
	return (days >= kMinStreakDays) ? days : 0;
}

namespace {

[[nodiscard]] QString AptosFamily() {
	static const auto family = [] {
		const auto families = QFontDatabase::families();
		for (const auto &name : { u"Aptos"_q, u"Aptos Display"_q }) {
			if (families.contains(name, Qt::CaseInsensitive)) {
				return QString(name);
			}
		}
		return QString();
	}();
	return family;
}

[[nodiscard]] QColor StreakColor(int days) {
	struct Stop {
		int days;
		int r;
		int g;
		int b;
	};
	// Color temperature inspired progression:
	// ember orange -> crimson red -> amber -> gold -> warm lime -> aqua -> sky blue -> azure -> deep sapphire.
	static constexpr Stop kStops[] = {
		{   3, 0xFF, 0x6B, 0x1A },
		{   7, 0xFF, 0x3B, 0x30 },
		{  14, 0xFF, 0x9F, 0x0A },
		{  30, 0xFF, 0xD6, 0x0A },
		{  60, 0xA8, 0xE8, 0x88 },
		{ 100, 0x5A, 0xD2, 0xC8 },
		{ 150, 0x2B, 0xB5, 0xFF },
		{ 240, 0x1E, 0x7B, 0xFF },
		{ 365, 0x2A, 0x52, 0xF0 },
	};
	if (days <= kStops[0].days) {
		return QColor(kStops[0].r, kStops[0].g, kStops[0].b);
	}
	constexpr auto kCount = int(sizeof(kStops) / sizeof(kStops[0]));
	for (auto i = 1; i < kCount; ++i) {
		if (days <= kStops[i].days) {
			const auto &a = kStops[i - 1];
			const auto &b = kStops[i];
			const auto t = std::clamp(
				double(days - a.days) / std::max(1, b.days - a.days),
				0.0,
				1.0);
			return QColor(
				int(std::round(a.r + (b.r - a.r) * t)),
				int(std::round(a.g + (b.g - a.g) * t)),
				int(std::round(a.b + (b.b - a.b) * t)));
		}
	}
	const auto &last = kStops[kCount - 1];
	return QColor(last.r, last.g, last.b);
}

[[nodiscard]] QFont StreakCountFont(const QFont &base, qreal height) {
	auto font = base;
	auto px = font.pixelSize();
	if (px <= 0 && font.pointSizeF() > 0) {
		px = std::max(10, int(std::round(font.pointSizeF() * 96.0 / 72.0)));
	}
	if (px <= 0) {
		px = std::max(12, int(std::round(height * 0.80)));
	}
	const auto targetPx = std::max(height * 0.88, px * 1.12);
	font.setPixelSize(std::clamp(int(std::round(targetPx)), 13, 24));
	if (const auto aptos = AptosFamily(); !aptos.isEmpty()) {
		font.setFamily(aptos);
		font.setWeight(QFont::Medium);
	} else {
		font.setWeight(QFont::DemiBold);
	}
	return font;
}

[[nodiscard]] qreal StreakFlameGap(qreal height) {
	return std::clamp(height * 0.12, 2.0, 3.5);
}

[[nodiscard]] qreal StreakIconHeight(qreal height) {
	return std::clamp(height * 0.86, 11.0, 19.0);
}

} // namespace

int StreakFlameWidth(int days, const QFont &baseFont, qreal height) {
	if (days < kMinStreakDays || height <= 0.) {
		return 0;
	}
	const auto text = QString::number(days);
	const auto font = StreakCountFont(baseFont, height);
	const auto metrics = QFontMetricsF(font);
	const auto iconH = StreakIconHeight(height);
	const auto iconW = iconH * 0.74;
	const auto gap = StreakFlameGap(height);
	const auto textW = std::ceil(metrics.horizontalAdvance(text));
	return int(std::ceil(iconW + gap + textW));
}

void PaintStreakFlame(QPainter &p, const QRectF &rect, int days) {
	if (days < kMinStreakDays || rect.isEmpty()) {
		return;
	}
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);

	const auto h = rect.height();
	const auto text = QString::number(days);
	const auto font = StreakCountFont(p.font(), h);
	p.setFont(font);
	const auto metrics = QFontMetricsF(font);
	const auto textW = std::ceil(metrics.horizontalAdvance(text));
	const auto iconH = StreakIconHeight(h);
	const auto iconW = iconH * 0.74;
	const auto gap = StreakFlameGap(h);
	const auto fx = rect.left();
	const auto fy = rect.center().y() - iconH * 0.5;

	const auto accent = StreakColor(days);

	auto pt = [&](double nx, double ny) {
		return QPointF(fx + nx * iconW, fy + ny * iconH);
	};
	auto flame = QPainterPath();
	flame.moveTo(pt(0.55, 0.03));
	flame.cubicTo(pt(0.57, 0.29), pt(0.93, 0.43), pt(0.93, 0.67));
	flame.cubicTo(pt(0.93, 0.86), pt(0.74, 0.98), pt(0.50, 0.98));
	flame.cubicTo(pt(0.25, 0.98), pt(0.08, 0.83), pt(0.08, 0.64));
	flame.cubicTo(pt(0.08, 0.44), pt(0.29, 0.32), pt(0.34, 0.17));
	flame.cubicTo(pt(0.39, 0.27), pt(0.42, 0.34), pt(0.41, 0.41));
	flame.cubicTo(pt(0.51, 0.30), pt(0.55, 0.17), pt(0.55, 0.03));
	flame.closeSubpath();

	auto pen = QPen(accent);
	pen.setWidthF(std::clamp(iconH * 0.115, 1.25, 2.1));
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	p.drawPath(flame);
	auto core = QPainterPath();
	core.moveTo(pt(0.53, 0.57));
	core.cubicTo(pt(0.52, 0.70), pt(0.69, 0.74), pt(0.59, 0.87));
	p.drawPath(core);

	p.setPen(accent);
	const auto capH = (metrics.capHeight() > 0.)
		? metrics.capHeight()
		: (metrics.ascent() * 0.72);
	const auto baselineY = rect.center().y() + capH * 0.5;
	p.drawText(QPointF(fx + iconW + gap, baselineY), text);
	p.restore();
}

void PaintChatListBanner(
		QPainter &p,
		const QRectF &rect,
		uint64 userId,
		qreal radius,
		bool active) {
	if (!userId || rect.isEmpty() || !ChatListBannersEnabled()) {
		return;
	}
	RequestProfile(userId);
	const auto banner = ProfileBannerFor(userId);
	const auto grad = banner.isNull() ? ProfileGradientFor(userId) : std::nullopt;
	if (banner.isNull() && !grad) {
		return;
	}
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	if (radius > 0.) {
		QPainterPath clip;
		clip.addRoundedRect(rect, radius, radius);
		p.setClipPath(clip, Qt::IntersectClip);
	} else {
		p.setClipRect(rect, Qt::IntersectClip);
	}
	if (!banner.isNull()) {
		const auto srcSize = banner.size();
		const auto dstAspect = rect.width() / std::max(1.0, rect.height());
		const auto srcAspect = double(srcSize.width()) / std::max(1, srcSize.height());
		auto srcRect = QRectF(0, 0, srcSize.width(), srcSize.height());
		if (srcAspect > dstAspect) {
			const auto w = srcSize.height() * dstAspect;
			srcRect = QRectF((srcSize.width() - w) * 0.5, 0, w, srcSize.height());
		} else {
			const auto h = srcSize.width() / dstAspect;
			srcRect = QRectF(0, (srcSize.height() - h) * 0.5, srcSize.width(), h);
		}
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.setOpacity(active ? 0.55 : 0.78);
		p.drawImage(rect, banner, srcRect);
		p.setOpacity(1.0);
	} else if (grad) {
		auto linear = QLinearGradient(rect.left(), rect.top(), rect.right(), rect.bottom());
		linear.setColorAt(0.0, grad->first);
		linear.setColorAt(1.0, grad->second);
		p.setOpacity(active ? 0.45 : 0.65);
		p.fillRect(rect, linear);
		p.setOpacity(1.0);
	}
	// Soft horizontal scrim so avatar, name, and preview text stay crisp & readable
	const auto dark = (st::windowBg->c.lightness() < 128);
	auto leftColor = dark ? QColor(12, 12, 16, 185) : QColor(255, 255, 255, 195);
	auto midColor = dark ? QColor(12, 12, 16, 115) : QColor(255, 255, 255, 120);
	auto rightColor = dark ? QColor(12, 12, 16, 32) : QColor(255, 255, 255, 36);
	auto scrim = QLinearGradient(rect.left(), 0, rect.right(), 0);
	scrim.setColorAt(0.0, leftColor);
	scrim.setColorAt(0.45, midColor);
	scrim.setColorAt(1.0, rightColor);
	p.fillRect(rect, scrim);
	p.restore();
}

void ClearProfileCache(uint64 userId) {
	if (!userId) {
		return;
	}
	auto &state = Data();
	auto &entry = state.profiles[userId];
	entry.fetchedAtMs = 0;
	entry.fetching = false;
	entry.info.bannerVersion = 0;
	entry.info.bannerImage = QImage();
	entry.info.bannerLoading = false;
	entry.info.bannerFailed = false;
	state.profileChanges.fire_copy(userId);
	RequestProfile(userId);
}

void InstallBannerFromFile(
		not_null<Window::SessionController*> controller,
		const QString &filePath,
		Fn<void(bool ok, QString status)> done) {
	if (filePath.isEmpty() || !QFile::exists(filePath)) {
		const auto msg = u"Файл изображения не найден."_q;
		controller->showToast(msg);
		if (done) {
			done(false, msg);
		}
		return;
	}
	const auto session = &controller->session();
	auto list = Storage::PrepareMediaList(
		QStringList{ filePath },
		st::sendMediaPreviewSize,
		session->premium());
	if (list.error != Ui::PreparedList::Error::None || list.files.empty()) {
		const auto msg = u"Не удалось загрузить изображение. Выберите PNG, JPG или WebP."_q;
		controller->showToast(msg);
		if (done) {
			done(false, msg);
		}
		return;
	}
	list.files.front().caption = TextWithTags{ u"/gram_banner"_q, {} };

	const auto weak = base::make_weak(controller.get());
	const auto selfId = session->userId().bare;
	const auto sharedList = std::make_shared<Ui::PreparedList>(std::move(list));
	const auto sendToPeer = [=](not_null<PeerData*> botPeer) {
		const auto strong = weak.get();
		if (!strong) {
			return;
		}
		const auto history = strong->session().data().history(botPeer);
		auto action = Api::SendAction(history);
		action.clearDraft = false;
		strong->session().api().sendFiles(
			std::move(*sharedList),
			SendMediaType::Photo,
			nullptr,
			action);
		Extera::Config::Instance().setBool(u"margy_profile_banners"_q, true);
		const auto okMsg = u"Баннер отправлен в @margy_app — скоро обновится в профиле!"_q;
		strong->showToast(okMsg);
		if (done) {
			done(true, okMsg);
		}
		base::call_delayed(3500, &strong->session(), [=] {
			ClearProfileCache(selfId);
		});
		base::call_delayed(8000, &strong->session(), [=] {
			ClearProfileCache(selfId);
		});
	};

	if (const auto existing = session->data().peerByUsername(u"margy_app"_q)) {
		sendToPeer(existing);
		return;
	}
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string("margy_app"),
		MTPstring()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		const auto strong = weak.get();
		if (!strong) {
			return;
		}
		const auto &data = result.data();
		strong->session().data().processUsers(data.vusers());
		strong->session().data().processChats(data.vchats());
		if (const auto peer = strong->session().data().peerLoaded(
			peerFromMTP(data.vpeer()))) {
			sendToPeer(peer);
		} else {
			const auto msg = u"Не удалось найти бота @margy_app."_q;
			strong->showToast(msg);
			if (done) {
				done(false, msg);
			}
		}
	}).fail([=](const MTP::Error &) {
		const auto strong = weak.get();
		if (!strong) {
			return;
		}
		const auto msg = u"Не удалось связаться с @margy_app. Проверьте соединение."_q;
		strong->showToast(msg);
		if (done) {
			done(false, msg);
		}
	}).send();
}

void PickAndInstallBanner(
		not_null<Window::SessionController*> controller,
		Fn<void(bool ok, QString status)> done) {
	const auto path = QFileDialog::getOpenFileName(
		nullptr,
		u"Выберите изображение для баннера профиля"_q,
		QString(),
		u"Изображения (*.png *.jpg *.jpeg *.webp);;Все файлы (*.*)"_q);
	if (path.isEmpty()) {
		return;
	}
	InstallBannerFromFile(controller, path, std::move(done));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	const auto selfId = controller->session().userId().bare;
	RequestProfile(selfId);

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"MargyGram"_q));
		box->setWidth(st::boxWideWidth);
		box->addButton(rpl::single(u"Готово"_q), [=] {
			box->closeBox();
		});

		const auto container = box->verticalLayout();

		// Banner preview card
		const auto preview = container->add(
			object_ptr<Ui::RpWidget>(container),
			QMargins(st::boxRowPadding.left(), 6, st::boxRowPadding.right(), 10));
		preview->resize(preview->width(), style::ConvertScale(116));
		preview->paintRequest() | rpl::on_next([=] {
			QPainter p(preview);
			auto hq = PainterHighQualityEnabler(p);
			const auto r = QRectF(preview->rect());
			const auto rad = style::ConvertScale(16.);
			QPainterPath clip;
			clip.addRoundedRect(r, rad, rad);
			p.save();
			p.setClipPath(clip);
			const auto banner = ProfileBannerFor(selfId);
			if (!banner.isNull()) {
				const auto srcSize = banner.size();
				const auto dstAspect = r.width() / std::max(1.0, r.height());
				const auto srcAspect = double(srcSize.width()) / std::max(1, srcSize.height());
				auto srcRect = QRectF(0, 0, srcSize.width(), srcSize.height());
				if (srcAspect > dstAspect) {
					const auto w = srcSize.height() * dstAspect;
					srcRect = QRectF((srcSize.width() - w) * 0.5, 0, w, srcSize.height());
				} else {
					const auto h = srcSize.width() / dstAspect;
					srcRect = QRectF(0, (srcSize.height() - h) * 0.5, srcSize.width(), h);
				}
				p.setRenderHint(QPainter::SmoothPixmapTransform, true);
				p.drawImage(r, banner, srcRect);
				auto scrim = QLinearGradient(0, r.bottom() - 40, 0, r.bottom());
				scrim.setColorAt(0.0, QColor(0, 0, 0, 0));
				scrim.setColorAt(1.0, QColor(0, 0, 0, 150));
				p.fillRect(r, scrim);
				p.setPen(Qt::white);
				p.setFont(st::semiboldFont->f);
				p.drawText(
					r.adjusted(14, 0, -14, -10),
					Qt::AlignLeft | Qt::AlignBottom,
					u"Ваш текущий баннер профиля"_q);
			} else {
				const auto dark = (st::windowBg->c.lightness() < 128);
				const auto pal = style::CurrentMd3Palette(dark);
				p.fillRect(r, pal.surfaceContainerHigh);
				p.setPen(st::windowSubTextFg->c);
				p.setFont(st::normalFont->f);
				p.drawText(
					r.adjusted(16, 0, -16, 0),
					Qt::AlignCenter | Qt::TextWordWrap,
					u"Баннер профиля пока не установлен.\nНажмите кнопку ниже, чтобы выбрать фото — MawGram сам отправит его в @margy_app."_q);
			}
			p.restore();
		}, preview->lifetime());

		ProfileChanges() | rpl::on_next([=](uint64 uid) {
			if (uid == selfId) {
				preview->update();
			}
		}, preview->lifetime());

		// Primary action: automatic banner installer
		const auto installBtn = container->add(
			object_ptr<Ui::RoundButton>(
				container,
				rpl::single(u"Выбрать фото и установить баннер"_q),
				st::defaultActiveButton),
			QMargins(st::boxRowPadding.left(), 0, st::boxRowPadding.right(), 6));
		installBtn->setFullWidth(st::boxWideWidth - st::boxRowPadding.left() - st::boxRowPadding.right());
		installBtn->setClickedCallback([=] {
			PickAndInstallBanner(controller);
		});

		const auto refreshBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Обновить баннер из @margy_app"_q),
				st::settingsButtonNoIcon));
		refreshBtn->setClickedCallback([=] {
			ClearProfileCache(selfId);
			controller->showToast(u"Обновляем баннер профиля..."_q);
		});

		const auto openBotBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Открыть бота @margy_app"_q),
				st::settingsButtonNoIcon));
		openBotBtn->setClickedCallback([=] {
			QDesktopServices::openUrl(QUrl(u"https://t.me/margy_app"_q));
		});

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(container, rpl::single(u"Элементы MargyGram"_q));

		const auto addToggle = [&](const QString &key, const QString &label) {
			const auto btn = container->add(
				object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(label),
					st::settingsButtonNoIcon));
			btn->toggleOn(rpl::single(Extera::Config::Instance().boolValue(key)));
			btn->toggledChanges() | rpl::on_next([=](bool on) {
				Extera::Config::Instance().setBool(key, on);
				if (key == u"margy_profile_banners"_q && on) {
					RequestProfile(selfId);
				}
				preview->update();
			}, btn->lifetime());
		};

		addToggle(u"margy_profile_banners"_q, u"Баннеры профилей"_q);
		addToggle(u"margy_chatlist_banners"_q, u"Баннеры в списке чатов"_q);
		addToggle(u"margy_badges"_q, u"Значки MargyGram"_q);
		addToggle(u"margy_othergram_badges"_q, u"Значки OtherGram"_q);
		addToggle(u"margy_profile_gradients"_q, u"Градиенты профилей"_q);
		addToggle(u"margy_streaks"_q, u"Серии сообщений (огоньки)"_q);
		addToggle(u"margy_markup"_q, u"Форматирование текста MargyGram"_q);

		Ui::AddSkip(container);
		Ui::AddDividerText(
			container,
			rpl::single(u"Все функции MargyGram включены по умолчанию — можно отключить лишнее. Форматирование применяется через ПКМ по выделенному тексту в поле ввода."_q));
	}));
}

} // namespace Maw::Margy
