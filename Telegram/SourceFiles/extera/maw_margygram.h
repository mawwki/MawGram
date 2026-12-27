#pragma once

#include "base/basic_types.h"
#include "ui/text/text_entity.h"

#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include <optional>
#include <vector>

class PeerData;
class QFont;
class QPainter;
class QRectF;

namespace Window {
class SessionController;
} // namespace Window

namespace Maw::Margy {

enum class BadgeSource {
	MargyGram,
	OtherGram,
	AyuExtera,
};

struct Badge {
	BadgeSource source = BadgeSource::MargyGram;
	QString id;
	QString title;
	QString about;
	QColor color;
	QString url;
	// OtherGram extras
	bool isCross = false;
	bool isRainbow = false;
};

struct ProfileInfo {
	qint64 bannerVersion = 0;
	std::optional<std::pair<QColor, QColor>> gradient;
	QImage bannerImage;
	bool bannerLoading = false;
	bool bannerFailed = false;
};

// Lifecycle
void Start();
void RefreshBadges(bool force = false);
[[nodiscard]] rpl::producer<> BadgesChanges();
[[nodiscard]] rpl::producer<uint64> ProfileChanges();

// Per-element settings toggles (all live in Settings -> Other)
[[nodiscard]] bool BadgesEnabled();
[[nodiscard]] bool OtherGramBadgesEnabled();
[[nodiscard]] bool MarkupEnabled();
[[nodiscard]] bool MarkupSizeEnabled();
[[nodiscard]] bool MarkupDimEnabled();
[[nodiscard]] bool MarkupRainbowEnabled();
[[nodiscard]] bool MarkupButtonEnabled();
[[nodiscard]] bool MarkupEmojiEnabled();
[[nodiscard]] bool MarkupOutlineEnabled();
[[nodiscard]] bool ProfileBannersEnabled();
[[nodiscard]] bool ChatListBannersEnabled();
[[nodiscard]] bool ProfileGradientsEnabled();
[[nodiscard]] bool StreaksEnabled();

// Badges API
[[nodiscard]] std::vector<Badge> BadgesFor(not_null<PeerData*> peer);
[[nodiscard]] std::vector<Badge> BadgesForPeerId(PeerId peerId);
[[nodiscard]] std::optional<Badge> PrimaryBadgeFor(not_null<PeerData*> peer);
[[nodiscard]] std::optional<Badge> PrimaryBadgeForPeerId(PeerId peerId);
[[nodiscard]] bool HasBadge(not_null<PeerData*> peer);
void PaintBadge(
	QPainter &p,
	const QRectF &rect,
	const Badge &badge,
	const QColor &foreground = QColor());

// MargeletMarkup (text formatting via invisible U+2060..U+2064 markers)
// Decodes markers in-place, strips invisible chars, adjusts existing entities,
// converts KIND_EMOJI -> CustomEmoji, KIND_BUTTON -> margybtn:// CustomUrl,
// and KIND_SIZE/DIM/RAINBOW/OUTLINE -> margyfmt:// CustomUrl for native rendering.
void DecodeMarkup(TextWithEntities &text);
[[nodiscard]] QString EncodeMarkup(
	int kind,
	int value,
	const QString &innerText,
	const QString &payload = QString());

// Check if a raw text contains any MargeletMarkup OPEN marker (U+2060).
[[nodiscard]] bool HasMarkup(const QString &text);

// Profile banners & gradients API
void RequestProfile(uint64 userId);
void ClearProfileCache(uint64 userId);
void InstallBannerFromFile(
	not_null<Window::SessionController*> controller,
	const QString &filePath,
	Fn<void(bool ok, QString status)> done = nullptr);
void PickAndInstallBanner(
	not_null<Window::SessionController*> controller,
	Fn<void(bool ok, QString status)> done = nullptr);
void ShowSettingsBox(not_null<Window::SessionController*> controller);
[[nodiscard]] QImage ProfileBannerFor(uint64 userId);
[[nodiscard]] std::optional<std::pair<QColor, QColor>> ProfileGradientFor(
	uint64 userId);
void PaintProfileBackdrop(
	QPainter &p,
	const QRectF &rect,
	uint64 userId,
	bool requestIfMissing = true);
void PaintChatListBanner(
	QPainter &p,
	const QRectF &rect,
	uint64 userId,
	qreal radius,
	bool active);

// Streaks API (local per-dialog consecutive days both sides wrote)
void RecordStreakMessage(uint64 peerId, int unixDate, bool isOut);
[[nodiscard]] int StreakDays(uint64 peerId);
[[nodiscard]] int StreakFlameWidth(
	int days,
	const QFont &baseFont,
	qreal height);
void PaintStreakFlame(QPainter &p, const QRectF &rect, int days);

} // namespace Maw::Margy
