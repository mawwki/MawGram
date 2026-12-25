#include "extera/maw_music_island.h"

#include "extera/extera_config.h"
#include "extera/maw_glass.h"
#include "extera/maw_motion.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "styles/style_chat.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/ui_utility.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/tooltip.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <map>
#include <set>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QGuiApplication>
#include <QtGui/QFontMetricsF>
#include <QtGui/QHideEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QRadialGradient>
#include <QtGui/QShowEvent>
#include <QtGui/QTextLayout>
#include <QtGui/QWheelEvent>
#include <QtGui/QWindow>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtSvg/QSvgRenderer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Maw::MusicIsland {
namespace {

constexpr auto kAudioType = AudioMsgId::Type::Song;
constexpr auto kMaxLyricsCache = 64;
constexpr auto kInstrumentalGapMs = crl::time(3500);
constexpr auto kVolumeWheelStep = 0.05;
constexpr auto kVolumeHudHideDelayMs = crl::time(1100);
constexpr auto kHoverHideDelayMs = crl::time(160);
constexpr auto kTooltipDelayMs = int32(400);

[[nodiscard]] int S(int px) {
	return style::ConvertScale(px);
}

[[nodiscard]] float64 Clamp01(float64 v) {
	return std::clamp(v, 0., 1.);
}

[[nodiscard]] QColor WithAlpha(QColor c, int a) {
	c.setAlpha(std::clamp(a, 0, 255));
	return c;
}

[[nodiscard]] QColor Blend(const QColor &a, const QColor &b, float64 t) {
	const auto k = Clamp01(t);
	return QColor(
		int(std::round(a.red() + (b.red() - a.red()) * k)),
		int(std::round(a.green() + (b.green() - a.green()) * k)),
		int(std::round(a.blue() + (b.blue() - a.blue()) * k)),
		int(std::round(a.alpha() + (b.alpha() - a.alpha()) * k)));
}

void DrawMusicNoteSvg(
		QPainter &p,
		const QPointF &center,
		int sizePx,
		const QColor &color) {
	if (sizePx <= 0 || color.alpha() <= 0) {
		return;
	}
	const auto dpr = p.device() ? p.device()->devicePixelRatioF() : 1.;
	const auto pixPx = std::max(1, int(std::round(sizePx * dpr)));
	const auto key = (uint64_t(pixPx & 0xFFFF) << 32)
		| uint64_t(color.rgb() & 0x00FFFFFF);

	static std::unordered_map<uint64_t, QPixmap> cache;
	if (cache.size() > 64) {
		cache.clear();
	}
	auto it = cache.find(key);
	if (it == cache.end()) {
		const auto hex = color.name(QColor::HexRgb).toLatin1();
		const auto svg = QByteArray(
			"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
			"<path fill=\"")
			+ hex
			+ "\" d=\"M12 3.5v10.2a3.4 3.4 0 1 0 2 3.1V8.2l5-1.3v4.8a3.4 3.4 0 1 0 2 3.1V4.5a1.2 1.2 0 0 0-1.5-1.16l-6.6 1.72A1.2 1.2 0 0 0 12 6.22V3.5Z\"/>"
			"</svg>";
		QPixmap pm(pixPx, pixPx);
		pm.fill(Qt::transparent);
		{
			QPainter sp(&pm);
			sp.setRenderHint(QPainter::Antialiasing, true);
			sp.setRenderHint(QPainter::SmoothPixmapTransform, true);
			QSvgRenderer(svg).render(&sp, QRectF(0., 0., pixPx, pixPx));
		}
		pm.setDevicePixelRatio(dpr);
		it = cache.emplace(key, std::move(pm)).first;
	}
	p.save();
	p.setOpacity(p.opacity() * (color.alpha() / 255.));
	p.setRenderHint(QPainter::SmoothPixmapTransform, true);
	p.drawPixmap(
		QPointF(center.x() - sizePx * 0.5, center.y() - sizePx * 0.5),
		it->second);
	p.restore();
}

struct LyricLine {
	crl::time time = -1;
	QString text;
};

enum class LyricsState {
	None,
	Loading,
	Synced,
	Plain,
};

struct CachedLyrics {
	LyricsState state = LyricsState::None;
	std::vector<LyricLine> lines;
};

[[nodiscard]] std::unordered_map<DocumentId, CachedLyrics> &LyricsCache() {
	static auto cache = std::unordered_map<DocumentId, CachedLyrics>();
	return cache;
}

[[nodiscard]] QNetworkAccessManager *SharedNetworkManager() {
	static auto manager = std::unique_ptr<QNetworkAccessManager>();
	if (!manager) {
		manager = std::make_unique<QNetworkAccessManager>();
	}
	return manager.get();
}

[[nodiscard]] std::vector<LyricLine> ParseSyncedLyrics(const QString &text) {
	static const auto re = QRegularExpression(
		u"^\\[(\\d+):(\\d+(?:\\.\\d+)?)\\]\\s*(.*)$"_q);
	auto result = std::vector<LyricLine>();
	for (const auto &rawLine : text.split('\n')) {
		const auto match = re.match(rawLine.trimmed());
		if (!match.hasMatch()) {
			continue;
		}
		result.push_back({
			.time = match.captured(1).toInt() * crl::time(60000)
				+ crl::time(match.captured(2).toDouble() * 1000.),
			.text = match.captured(3).trimmed(),
		});
	}
	return result;
}

[[nodiscard]] QString CleanTrackName(QString text) {
	static const auto brackets = QRegularExpression(
		u"\\s*[\\(\\[\\{][^\\)\\]\\}]*[\\)\\]\\}]"_q);
	static const auto feat = QRegularExpression(
		u"\\s+(feat\\.?|ft\\.?|featuring)\\s+.*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	static const auto extra = QRegularExpression(
		u"\\s*-\\s*(official|lyrics?|audio|video|remaster).*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	text.replace(brackets, QString());
	text.replace(feat, QString());
	text.replace(extra, QString());
	return text.trimmed();
}

struct AmbientCoverData {
	QImage image;
	std::array<QColor, 4> palette;
	bool isLight = false;
};

// Fast 3-pass box blur on small RGBA album art + 4-quadrant vibrant palette extraction.
[[nodiscard]] AmbientCoverData BuildAmbientBackdrop(const QImage &cover) {
	if (cover.isNull()) {
		return {};
	}
	constexpr auto kSize = 72;
	QImage img = cover
		.scaled(kSize, kSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
		.convertToFormat(QImage::Format_ARGB32);

	double totalLum = 0.;
	const double pixelCount = double(img.width() * img.height());

	struct QuadBest {
		int bestScore = -1;
		QColor bestColor;
		int64 sumR = 0, sumG = 0, sumB = 0, cnt = 0;
	};
	std::array<QuadBest, 4> quads;
	const int halfW = img.width() / 2;
	const int halfH = img.height() / 2;

	for (int y = 0; y < img.height(); ++y) {
		auto *row = reinterpret_cast<QRgb*>(img.scanLine(y));
		for (int x = 0; x < img.width(); ++x) {
			QColor c = QColor::fromRgba(row[x]);
			int h = 0, s = 0, l = 0;
			c.getHsl(&h, &s, &l);
			if (h >= 0) {
				s = std::min(255, int(s * 1.35 + 14));
			}
			l = std::clamp(l, 16, 242);
			c.setHsl(h, s, l, 255);
			row[x] = c.rgba();
			totalLum += 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue();

			const int qIdx = (y >= halfH ? 2 : 0) + (x >= halfW ? 1 : 0);
			auto &qb = quads[qIdx];
			qb.sumR += c.red();
			qb.sumG += c.green();
			qb.sumB += c.blue();
			++qb.cnt;
			// Prefer rich chromatic samples that aren't near-black or near-white.
			const int lumPenalty = std::abs(l - 128);
			const int score = s * 2 - lumPenalty;
			if (score > qb.bestScore) {
				qb.bestScore = score;
				qb.bestColor = c;
			}
		}
	}
	const bool isLight = (pixelCount > 0.) && ((totalLum / pixelCount) > 152.);
	std::array<QColor, 4> palette;
	for (int i = 0; i < 4; ++i) {
		if (quads[i].bestScore > 20 && quads[i].bestColor.isValid()) {
			palette[i] = quads[i].bestColor;
		} else if (quads[i].cnt > 0) {
			palette[i] = QColor(
				int(quads[i].sumR / quads[i].cnt),
				int(quads[i].sumG / quads[i].cnt),
				int(quads[i].sumB / quads[i].cnt));
		} else {
			palette[i] = QColor(64, 96, 160);
		}
	}

	constexpr auto kRadius = 6;
	QImage tmp(img.size(), QImage::Format_ARGB32);
	const int w = img.width();
	const int h = img.height();
	for (int pass = 0; pass < 3; ++pass) {
		for (int y = 0; y < h; ++y) {
			const auto *src = reinterpret_cast<const QRgb*>(img.constScanLine(y));
			auto *dst = reinterpret_cast<QRgb*>(tmp.scanLine(y));
			for (int x = 0; x < w; ++x) {
				int r = 0, g = 0, b = 0, cnt = 0;
				const int x0 = std::max(0, x - kRadius);
				const int x1 = std::min(w - 1, x + kRadius);
				for (int ix = x0; ix <= x1; ++ix) {
					r += qRed(src[ix]);
					g += qGreen(src[ix]);
					b += qBlue(src[ix]);
					++cnt;
				}
				dst[x] = qRgba(r / cnt, g / cnt, b / cnt, 255);
			}
		}
		for (int y = 0; y < h; ++y) {
			auto *dst = reinterpret_cast<QRgb*>(img.scanLine(y));
			const int y0 = std::max(0, y - kRadius);
			const int y1 = std::min(h - 1, y + kRadius);
			for (int x = 0; x < w; ++x) {
				int r = 0, g = 0, b = 0, cnt = 0;
				for (int iy = y0; iy <= y1; ++iy) {
					const auto px = reinterpret_cast<const QRgb*>(tmp.constScanLine(iy))[x];
					r += qRed(px);
					g += qGreen(px);
					b += qBlue(px);
					++cnt;
				}
				dst[x] = qRgba(r / cnt, g / cnt, b / cnt, 255);
			}
		}
	}
	return { std::move(img), palette, isLight };
}

void DrawRoundedCover(
		QPainter &p,
		const QRectF &rect,
		qreal radius,
		const QPixmap &cover,
		const QColor &placeholderBg,
		const QColor &iconColor) {
	p.save();
	QPainterPath clip;
	clip.addRoundedRect(rect, radius, radius);
	p.setClipPath(clip, Qt::IntersectClip);
	if (!cover.isNull()) {
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		const auto srcSize = cover.size();
		const auto scale = std::max(
			rect.width() / std::max(1, srcSize.width()),
			rect.height() / std::max(1, srcSize.height()));
		const auto drawW = srcSize.width() * scale;
		const auto drawH = srcSize.height() * scale;
		const auto drawRect = QRectF(
			rect.center().x() - drawW * 0.5,
			rect.center().y() - drawH * 0.5,
			drawW,
			drawH);
		p.drawPixmap(drawRect, cover, QRectF(cover.rect()));
	} else {
		p.setPen(Qt::NoPen);
		p.setBrush(placeholderBg);
		p.drawRect(rect);
		const auto iconSz = std::max(10, int(rect.width() * 0.58));
		DrawMusicNoteSvg(p, rect.center(), iconSz, iconColor);
	}
	p.restore();
}

void DrawMiniEqualizer(
		QPainter &p,
		const QPointF &center,
		qreal maxH,
		float64 phaseSec,
		bool playing,
		const QColor &color) {
	p.save();
	p.setPen(Qt::NoPen);
	p.setBrush(color);
	const qreal barW = std::max(1.8, maxH * 0.17);
	const qreal gap = barW * 1.45;
	constexpr float64 kFreqs[3] = { 5.4, 7.1, 6.2 };
	constexpr float64 kPhase[3] = { 0.0, 1.4, 2.7 };
	for (int i = 0; i < 3; ++i) {
		const auto amp = playing
			? (0.28 + 0.72 * (0.5 + 0.5 * std::sin(phaseSec * kFreqs[i] + kPhase[i])))
			: 0.25;
		const auto h = maxH * amp;
		const auto x = center.x() + (i - 1) * gap - barW * 0.5;
		const auto y = center.y() - h * 0.5;
		p.drawRoundedRect(QRectF(x, y, barW, h), barW * 0.5, barW * 0.5);
	}
	p.restore();
}

void DrawPulsingDots(
		QPainter &p,
		const QPointF &center,
		qreal dotR,
		qreal spacing,
		float64 phaseSec,
		const QColor &baseColor) {
	p.save();
	p.setPen(Qt::NoPen);
	for (int i = 0; i < 3; ++i) {
		const auto wave = 0.5 + 0.5 * std::sin(phaseSec * 3.4 - i * 0.85);
		const auto r = dotR * (0.75 + 0.30 * wave);
		const auto alpha = int(baseColor.alpha() * (0.30 + 0.70 * wave));
		const auto x = center.x() + (i - 1) * spacing;
		const auto y = center.y() - dotR * 0.25 * wave;
		p.setBrush(WithAlpha(baseColor, alpha));
		p.drawEllipse(QPointF(x, y), r, r);
	}
	p.restore();
}

void DrawKaraokeText(
		QPainter &p,
		const QRectF &rect,
		const QString &text,
		const QFont &font,
		float64 progress,
		const QColor &brightColor,
		const QColor &dimColor,
		int align) {
	p.save();
	p.setFont(font);
	const auto fm = QFontMetricsF(font);
	const auto textW = std::max(1., fm.horizontalAdvance(text));
	qreal startX = rect.left();
	if (align & Qt::AlignHCenter) {
		startX = rect.center().x() - textW * 0.5;
	} else if (align & Qt::AlignRight) {
		startX = rect.right() - textW;
	}
	const auto prog = Clamp01(progress);
	if (prog <= 0.002) {
		p.setPen(dimColor);
		p.drawText(rect, align, text);
	} else if (prog >= 0.998) {
		p.setPen(brightColor);
		p.drawText(rect, align, text);
	} else {
		const auto feather = 0.14;
		const auto s1 = Clamp01(prog - feather);
		const auto s2 = Clamp01(prog + feather);
		QLinearGradient grad(startX, 0., startX + textW, 0.);
		grad.setColorAt(0., brightColor);
		grad.setColorAt(s1, brightColor);
		grad.setColorAt(s2, dimColor);
		grad.setColorAt(1., dimColor);
		p.setPen(QPen(QBrush(grad), 0.));
		p.drawText(rect, align, text);
	}
	p.restore();
}

// ============================================================================
// Shared Track + Lyrics Wallpaper State
// ============================================================================
struct WallpaperSubLine {
	QString text;
	qreal yOffset = 0.;
	qreal width = 0.;
	qreal height = 0.;
	qreal startRatio = 0.;
	qreal endRatio = 1.;
};

struct WallpaperLayoutLine {
	int index = -1;
	QString text;
	std::vector<WallpaperSubLine> subLines;
	qreal top = 0.;
	qreal height = 0.;
	float64 focus = 0.;
	bool empty = false;
};

struct SharedState {
	DocumentId docId = 0;
	FullMsgId contextId;
	QString title;
	QString artist;
	QPixmap cover;
	QImage ambientBackdrop;
	std::array<QColor, 4> ambientPalette;
	bool backdropIsLight = false;
	QImage prevAmbientBackdrop;
	std::array<QColor, 4> prevAmbientPalette;
	bool prevBackdropIsLight = false;
	Ui::Animations::Simple backdropCrossfadeAnim;
	QImage ambientScratch;
	QPixmap ambientFrameCache;
	crl::time ambientFrameLastMs = 0;
	bool ambientFrameDirty = true;

	bool active = false;
	bool playing = false;
	bool hasPrevious = false;
	bool hasNext = false;
	crl::time durationMs = 0;

	// Monotonic drift-smoothed clock
	float64 reportedMs = 0.;
	float64 smoothMs = 0.;
	crl::time lastTickMs = 0;
	bool clockInitialized = false;

	LyricsState lyricsState = LyricsState::None;
	std::vector<LyricLine> lyrics;

	// Lyrics Wallpaper mode (painted directly behind chat messages!)
	bool wallpaperEnabled = false;
	Ui::Animations::Simple wallpaperFadeAnim;
	float64 phaseSec = 0.;
	float64 wpScroll = 0.;
	float64 wpTargetScroll = 0.;
	std::vector<WallpaperLayoutLine> wpLines;
	qreal wpTotalHeight = 0.;
	int wpLayoutWidth = 0;
	DocumentId wpLayoutDocId = 0;
	LyricsState wpLayoutState = LyricsState::None;
	int wpLayoutCount = 0;
	QFont wpSyncedFont;
	QFont wpPlainFont;
	QFont wpSubFont;
	bool wpFontsReady = false;
	QPixmap wpLayer;
	qreal wpLayerDpr = 0.;
	std::vector<QPointer<QWidget>> wallpaperTargets;

	void ensureFonts() {
		if (wpFontsReady) {
			return;
		}
		const auto baseFamily = style::font(S(14), 0, 0)->f.family();
		wpSyncedFont = QFont(baseFamily);
		wpSyncedFont.setPixelSize(S(30));
		wpSyncedFont.setWeight(QFont::Bold);

		wpPlainFont = QFont(baseFamily);
		wpPlainFont.setPixelSize(S(21));
		wpPlainFont.setWeight(QFont::DemiBold);

		wpSubFont = QFont(baseFamily);
		wpSubFont.setPixelSize(S(15));
		wpSubFont.setWeight(QFont::Medium);
		wpFontsReady = true;
	}

	void setAmbientCover(const QImage &coverImg) {
		if (coverImg.isNull()) {
			if (!ambientBackdrop.isNull()) {
				prevAmbientBackdrop = std::move(ambientBackdrop);
				prevAmbientPalette = ambientPalette;
				prevBackdropIsLight = backdropIsLight;
				ambientBackdrop = QImage();
				backdropIsLight = false;
				backdropCrossfadeAnim.start(
					[this] {
						ambientFrameDirty = true;
						repaintTargets();
					},
					0.,
					1.,
					Maw::Motion::Enabled() ? 650 : 1,
					anim::easeOutCubic);
			}
			ambientFrameDirty = true;
			return;
		}
		auto data = BuildAmbientBackdrop(coverImg);
		if (!ambientBackdrop.isNull()) {
			prevAmbientBackdrop = std::move(ambientBackdrop);
			prevAmbientPalette = ambientPalette;
			prevBackdropIsLight = backdropIsLight;
			backdropCrossfadeAnim.start(
				[this] {
					ambientFrameDirty = true;
					repaintTargets();
				},
				0.,
				1.,
				Maw::Motion::Enabled() ? 700 : 1,
				anim::easeOutCubic);
		} else {
			prevAmbientBackdrop = QImage();
		}
		ambientBackdrop = std::move(data.image);
		ambientPalette = data.palette;
		backdropIsLight = data.isLight;
		ambientFrameDirty = true;
	}

	void ensureAmbientFrame(bool isLightBg) {
		const auto now = crl::now();
		const auto minInterval = backdropCrossfadeAnim.animating() ? 50 : 120;
		if (!ambientFrameDirty
			&& !ambientFrameCache.isNull()
			&& (now - ambientFrameLastMs) < minInterval) {
			return;
		}
		ambientFrameLastMs = now;
		ambientFrameDirty = false;

		constexpr auto kW = 160;
		constexpr auto kH = 96;
		if (ambientScratch.size() != QSize(kW, kH)) {
			ambientScratch = QImage(kW, kH, QImage::Format_ARGB32_Premultiplied);
		}

		QPainter ap(&ambientScratch);
		ap.setRenderHint(QPainter::SmoothPixmapTransform, true);
		ap.setCompositionMode(QPainter::CompositionMode_Source);

		const auto crossfade = backdropCrossfadeAnim.animating()
			? Clamp01(backdropCrossfadeAnim.value(1.))
			: 1.;

		const auto drawBase = [&](const QImage &img, qreal opacity) {
			if (opacity <= 0.002) {
				return;
			}
			ap.setOpacity(opacity);
			if (!img.isNull()) {
				ap.save();
				const auto cx = kW * 0.5;
				const auto cy = kH * 0.5;
				const auto sc = 1.26 + 0.05 * std::sin(phaseSec * 0.17);
				const auto dx = std::sin(phaseSec * 0.12) * kW * 0.04;
				const auto dy = std::cos(phaseSec * 0.10) * kH * 0.04;
				ap.translate(cx + dx, cy + dy);
				ap.rotate(std::sin(phaseSec * 0.07) * 6.0);
				ap.scale(sc, sc);
				ap.drawImage(QRectF(-cx, -cy, kW, kH), img);
				ap.restore();
			} else {
				const auto accent = Maw::Glass::AccentColor();
				const auto c1 = Blend(QColor(14, 14, 22), accent, 0.45);
				const auto c2 = Blend(QColor(10, 10, 16), accent, 0.18);
				QLinearGradient bg(0., 0., kW, kH);
				bg.setColorAt(0., c1);
				bg.setColorAt(1., c2);
				ap.fillRect(0, 0, kW, kH, bg);
			}
		};

		if (crossfade < 0.998 && !prevAmbientBackdrop.isNull()) {
			drawBase(prevAmbientBackdrop, 1.0);
			ap.setCompositionMode(QPainter::CompositionMode_SourceOver);
			drawBase(ambientBackdrop, crossfade);
		} else {
			drawBase(ambientBackdrop, 1.0);
		}

		// Flowing cover-derived color blobs (Lissajous orbits for living mesh motion)
		ap.setOpacity(1.0);
		ap.setCompositionMode(isLightBg
			? QPainter::CompositionMode_SourceOver
			: QPainter::CompositionMode_Screen);

		std::array<QColor, 4> activePal = ambientPalette;
		if (ambientBackdrop.isNull()) {
			const auto accent = Maw::Glass::AccentColor();
			activePal = {
				accent,
				Blend(accent, QColor(90, 140, 255), 0.45),
				Blend(accent, QColor(220, 90, 180), 0.40),
				Blend(accent, QColor(70, 210, 190), 0.35),
			};
		} else if (crossfade < 0.998 && !prevAmbientBackdrop.isNull()) {
			for (int i = 0; i < 4; ++i) {
				activePal[i] = Blend(prevAmbientPalette[i], ambientPalette[i], crossfade);
			}
		}

		struct BlobSpec {
			float64 fx, fy, px, py, radiusFrac;
			int alphaDark, alphaLight;
		};
		constexpr BlobSpec kBlobs[4] = {
			{ 0.21, 0.16, 0.0, 0.8, 0.56, 118, 62 },
			{ 0.17, 0.25, 1.9, 2.5, 0.52, 108, 56 },
			{ 0.27, 0.19, 3.6, 1.1, 0.48, 96, 48 },
			{ 0.14, 0.22, 4.9, 3.9, 0.50, 92, 46 },
		};
		for (int i = 0; i < 4; ++i) {
			const auto &b = kBlobs[i];
			const auto bx = kW * (0.5 + 0.36 * std::sin(phaseSec * b.fx + b.px));
			const auto by = kH * (0.5 + 0.36 * std::cos(phaseSec * b.fy + b.py));
			const auto rad = kW * b.radiusFrac;
			const auto col = activePal[i];
			const auto a = isLightBg ? b.alphaLight : b.alphaDark;
			QRadialGradient rg(QPointF(bx, by), rad);
			rg.setColorAt(0.0, WithAlpha(col, a));
			rg.setColorAt(0.55, WithAlpha(col, a / 3));
			rg.setColorAt(1.0, WithAlpha(col, 0));
			ap.fillRect(0, 0, kW, kH, rg);
		}

		// Subtle drifting diagonal shimmer wave
		ap.setCompositionMode(QPainter::CompositionMode_SourceOver);
		const auto wavePos = 0.5 + 0.42 * std::sin(phaseSec * 0.31);
		QLinearGradient shimmer(0., 0., kW, kH);
		shimmer.setColorAt(0.0, QColor(255, 255, 255, 0));
		shimmer.setColorAt(Clamp01(wavePos - 0.18), QColor(255, 255, 255, 0));
		shimmer.setColorAt(Clamp01(wavePos), QColor(255, 255, 255, isLightBg ? 30 : 20));
		shimmer.setColorAt(Clamp01(wavePos + 0.18), QColor(255, 255, 255, 0));
		shimmer.setColorAt(1.0, QColor(255, 255, 255, 0));
		ap.fillRect(0, 0, kW, kH, shimmer);

		// Bake tint & vignette directly into the 160x96 cache instead of evaluating
		// a full-screen QRadialGradient on every widget slice every frame!
		if (isLightBg) {
			ap.fillRect(0, 0, kW, kH, QColor(250, 250, 252, 76));
			QRadialGradient vig(QPointF(kW * 0.5, kH * 0.5), std::hypot(kW, kH) * 0.68);
			vig.setColorAt(0., QColor(255, 255, 255, 0));
			vig.setColorAt(1., QColor(0, 0, 0, 32));
			ap.fillRect(0, 0, kW, kH, vig);
		} else {
			ap.fillRect(0, 0, kW, kH, QColor(8, 8, 12, 112));
			QRadialGradient vig(QPointF(kW * 0.5, kH * 0.5), std::hypot(kW, kH) * 0.64);
			vig.setColorAt(0., QColor(0, 0, 0, 0));
			vig.setColorAt(1., QColor(0, 0, 0, 108));
			ap.fillRect(0, 0, kW, kH, vig);
		}

		ap.end();
		ambientFrameCache = QPixmap::fromImage(ambientScratch);
	}

	void registerTarget(QWidget *w) {
		if (!w) {
			return;
		}
		for (const auto &existing : wallpaperTargets) {
			if (existing == w) {
				return;
			}
		}
		wallpaperTargets.push_back(w);
	}

	void repaintTargets() {
		wallpaperTargets.erase(
			std::remove_if(
				wallpaperTargets.begin(),
				wallpaperTargets.end(),
				[](const QPointer<QWidget> &w) { return !w; }),
			wallpaperTargets.end());
		for (const auto &w : wallpaperTargets) {
			if (w && w->isVisible()) {
				w->update();
			}
		}
	}

	void setWallpaperEnabled(bool value) {
		if (wallpaperEnabled == value) {
			return;
		}
		wallpaperEnabled = value;
		const auto from = wallpaperFadeAnim.value(value ? 0. : 1.);
		wallpaperFadeAnim.start(
			[this] { repaintTargets(); },
			from,
			value ? 1. : 0.,
			Maw::Motion::Enabled() ? (value ? 420 : 300) : 1,
			anim::easeOutCubic);
		for (auto *top : QApplication::topLevelWidgets()) {
			if (top && top->isVisible()) {
				top->update();
				for (auto *child : top->findChildren<QWidget*>()) {
					if (child && child->isVisible()) {
						child->update();
					}
				}
			}
		}
		repaintTargets();
	}

	[[nodiscard]] float64 wallpaperAlpha() const {
		return Clamp01(wallpaperFadeAnim.value(wallpaperEnabled ? 1. : 0.));
	}

	void syncReportedTime(crl::time posMs, bool isPlaying) {
		const auto now = crl::now();
		reportedMs = float64(std::max<crl::time>(0, posMs));
		if (!clockInitialized) {
			smoothMs = reportedMs;
			lastTickMs = now;
			clockInitialized = true;
			return;
		}
		const auto diff = reportedMs - smoothMs;
		if (std::abs(diff) >= 420. || !isPlaying) {
			smoothMs = reportedMs;
		}
		lastTickMs = now;
	}

	void advanceClock(float64 dtSec) {
		const auto now = crl::now();
		if (!clockInitialized) {
			lastTickMs = now;
			return;
		}
		const auto dtMs = std::clamp(float64(now - lastTickMs), 0., 64.);
		lastTickMs = now;
		phaseSec += dtSec;
		if (!playing) {
			return;
		}
		const auto drift = reportedMs - smoothMs;
		const auto rate = std::clamp(1.0 + drift * 0.0022, 0.92, 1.08);
		smoothMs += dtMs * rate;
		if (durationMs > 0 && smoothMs > float64(durationMs)) {
			smoothMs = float64(durationMs);
		}
	}

	[[nodiscard]] crl::time currentTimeMs() const {
		return crl::time(std::max(0., smoothMs));
	}

	[[nodiscard]] int activeLineIndex() const {
		if (lyricsState != LyricsState::Synced || lyrics.empty()) {
			return -1;
		}
		const auto t = currentTimeMs();
		int idx = -1;
		for (int i = 0; i < int(lyrics.size()); ++i) {
			if (lyrics[i].time <= t) {
				idx = i;
			} else {
				break;
			}
		}
		return idx;
	}

	[[nodiscard]] bool isInstrumentalNow() const {
		if (lyricsState != LyricsState::Synced || lyrics.empty()) {
			return false;
		}
		const auto idx = activeLineIndex();
		if (idx < 0) {
			return lyrics[0].time >= kInstrumentalGapMs;
		}
		return lyrics[idx].text.isEmpty();
	}

	[[nodiscard]] float64 lineProgress(int idx) const {
		if (idx < 0 || idx >= int(lyrics.size())) {
			return 0.;
		}
		const auto start = float64(lyrics[idx].time);
		const auto end = (idx + 1 < int(lyrics.size()))
			? float64(lyrics[idx + 1].time)
			: float64(std::max(durationMs, lyrics[idx].time + crl::time(4000)));
		const auto span = std::max(600., end - start);
		return Clamp01((smoothMs - start) / span);
	}

	void ensureWallpaperLayout(int vpW, int vpH) {
		ensureFonts();
		const auto isSynced = (lyricsState == LyricsState::Synced);
		if (wpLayoutWidth == vpW
			&& wpLayoutDocId == docId
			&& wpLayoutState == lyricsState
			&& wpLayoutCount == int(lyrics.size())) {
			return;
		}
		wpLayoutWidth = vpW;
		wpLayoutDocId = docId;
		wpLayoutState = lyricsState;
		wpLayoutCount = int(lyrics.size());

		wpLines.clear();
		wpTotalHeight = 0.;
		if (lyrics.empty()) {
			return;
		}
		const auto &font = isSynced ? wpSyncedFont : wpPlainFont;
		const auto fm = QFontMetricsF(font);
		// Reserve ~5% horizontal headroom for subtle 1.045x scale-up without clipping.
		const auto maxTextW = std::max(140., double(vpW - S(24)) * 0.94);
		qreal y = isSynced ? vpH * 0.22 : S(32);
		const auto lineGap = isSynced ? S(28) : S(16);
		const auto curActive = isSynced ? activeLineIndex() : -1;

		QTextOption opt;
		opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
		opt.setAlignment(Qt::AlignLeft);

		for (int i = 0; i < int(lyrics.size()); ++i) {
			const auto &line = lyrics[i];
			if (line.text.isEmpty()) {
				wpLines.push_back({
					.index = i,
					.text = QString(),
					.subLines = {},
					.top = y,
					.height = qreal(S(32)),
					.focus = (i == curActive) ? 1. : 0.,
					.empty = true,
				});
				y += S(32) + lineGap * 0.6;
				continue;
			}

			QTextLayout tl(line.text, font);
			tl.setTextOption(opt);
			tl.beginLayout();
			std::vector<WallpaperSubLine> subs;
			qreal localY = 0.;
			qreal totalSubW = 0.;
			while (true) {
				auto tlLine = tl.createLine();
				if (!tlLine.isValid()) {
					break;
				}
				tlLine.setLineWidth(maxTextW);
				tlLine.setPosition(QPointF(0., localY));
				const auto subText = line.text.mid(
					tlLine.textStart(),
					tlLine.textLength()).trimmed();
				const auto subW = std::max(1., fm.horizontalAdvance(subText));
				const auto subH = std::max(fm.height(), tlLine.height());
				subs.push_back({
					.text = subText,
					.yOffset = localY,
					.width = subW,
					.height = subH,
					.startRatio = 0.,
					.endRatio = 1.,
				});
				totalSubW += subW;
				localY += subH * 1.12;
			}
			tl.endLayout();

			if (subs.empty()) {
				subs.push_back({
					.text = line.text,
					.yOffset = 0.,
					.width = std::max(1., fm.horizontalAdvance(line.text)),
					.height = fm.height(),
					.startRatio = 0.,
					.endRatio = 1.,
				});
				totalSubW = subs[0].width;
				localY = subs[0].height;
			} else if (totalSubW > 0.) {
				qreal acc = 0.;
				for (auto &sub : subs) {
					sub.startRatio = acc / totalSubW;
					acc += sub.width;
					sub.endRatio = acc / totalSubW;
				}
			}

			const auto h = std::max(fm.height() * 1.15, localY);
			wpLines.push_back({
				.index = i,
				.text = line.text,
				.subLines = std::move(subs),
				.top = y,
				.height = h,
				.focus = (i == curActive) ? 1. : 0.,
				.empty = false,
			});
			y += h + lineGap;
		}
		wpTotalHeight = y + vpH * 0.42;
	}
};

[[nodiscard]] SharedState &GlobalState() {
	static SharedState state;
	static bool cleanupRegistered = false;
	if (!cleanupRegistered) {
		if (const auto app = QCoreApplication::instance()) {
			cleanupRegistered = true;
			QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
				auto &s = GlobalState();
				s.backdropCrossfadeAnim.stop();
				s.wallpaperFadeAnim.stop();
				s.cover = QPixmap();
				s.ambientFrameCache = QPixmap();
				s.wpLayer = QPixmap();
				s.wallpaperTargets.clear();
			});
		}
	}
	return state;
}

QPointer<Widget> &ActiveIslandWidget() {
	static QPointer<Widget> instance;
	return instance;
}

[[nodiscard]] rpl::event_stream<> &GlobalLayoutChanges() {
	static rpl::event_stream<> stream;
	return stream;
}

struct TopBarInsetEntry {
	QPointer<const QWidget> bar;
	int leftTaken = 0;
	int rightTaken = 0;
};

[[nodiscard]] std::vector<TopBarInsetEntry> &TopBarInsets() {
	static std::vector<TopBarInsetEntry> entries;
	return entries;
}

[[nodiscard]] bool TopBarMatchesAnchor(
		const QWidget *bar,
		const QWidget *islandParent,
		const QWidget *islandWindow,
		const QRect &anchorArea) {
	if (!bar
		|| !islandParent
		|| !islandWindow
		|| anchorArea.isEmpty()
		|| !bar->isVisible()
		|| bar->window() != islandWindow
		|| !islandParent->isAncestorOf(bar)
		|| bar->width() <= 0
		|| bar->height() <= 0) {
		return false;
	}
	const auto mapped = QRect(
		bar->mapTo(islandParent, QPoint(0, 0)),
		bar->size());
	return std::abs(mapped.left() - anchorArea.left()) <= S(4)
		&& std::abs(mapped.width() - anchorArea.width()) <= S(4)
		&& mapped.top() <= anchorArea.top() + S(4)
		&& mapped.bottom() >= anchorArea.top();
}

enum class ControlButton {
	Previous = 0,
	PlayPause = 1,
	Next = 2,
	Lyrics = 3,
	GoToMessage = 4,
};

void PaintPrevIcon(QPainter &p, const QPointF &c, qreal iconSz, const QColor &fg) {
	const auto u = iconSz / 24.;
	QPainterPath bar;
	bar.addRoundedRect(
		QRectF(c.x() - 7.0 * u, c.y() - 6.0 * u, 2.3 * u, 12.0 * u),
		1.15 * u,
		1.15 * u);
	p.save();
	p.setPen(Qt::NoPen);
	p.setBrush(fg);
	p.drawPath(bar);

	QPainterPath tri;
	tri.moveTo(c.x() - 3.6 * u, c.y());
	tri.lineTo(c.x() + 6.4 * u, c.y() - 5.8 * u);
	tri.lineTo(c.x() + 6.4 * u, c.y() + 5.8 * u);
	tri.closeSubpath();
	p.setPen(QPen(fg, 1.2 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(fg);
	p.drawPath(tri);
	p.restore();
}

void PaintPlayPauseIcon(
		QPainter &p,
		const QPointF &c,
		qreal iconSz,
		const QColor &fg,
		bool playing) {
	const auto u = iconSz / 24.;
	p.save();
	if (playing) {
		QPainterPath bars;
		bars.addRoundedRect(
			QRectF(c.x() - 5.2 * u, c.y() - 6.2 * u, 3.5 * u, 12.4 * u),
			1.75 * u,
			1.75 * u);
		bars.addRoundedRect(
			QRectF(c.x() + 1.7 * u, c.y() - 6.2 * u, 3.5 * u, 12.4 * u),
			1.75 * u,
			1.75 * u);
		p.setPen(Qt::NoPen);
		p.setBrush(fg);
		p.drawPath(bars);
	} else {
		QPainterPath tri;
		tri.moveTo(c.x() - 4.4 * u, c.y() - 6.4 * u);
		tri.lineTo(c.x() + 6.8 * u, c.y());
		tri.lineTo(c.x() - 4.4 * u, c.y() + 6.4 * u);
		tri.closeSubpath();
		p.setPen(QPen(fg, 1.4 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(fg);
		p.drawPath(tri);
	}
	p.restore();
}

void PaintNextIcon(QPainter &p, const QPointF &c, qreal iconSz, const QColor &fg) {
	const auto u = iconSz / 24.;
	p.save();
	QPainterPath tri;
	tri.moveTo(c.x() - 6.4 * u, c.y() - 5.8 * u);
	tri.lineTo(c.x() + 3.6 * u, c.y());
	tri.lineTo(c.x() - 6.4 * u, c.y() + 5.8 * u);
	tri.closeSubpath();
	p.setPen(QPen(fg, 1.2 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(fg);
	p.drawPath(tri);

	QPainterPath bar;
	bar.addRoundedRect(
		QRectF(c.x() + 4.7 * u, c.y() - 6.0 * u, 2.3 * u, 12.0 * u),
		1.15 * u,
		1.15 * u);
	p.setPen(Qt::NoPen);
	p.setBrush(fg);
	p.drawPath(bar);
	p.restore();
}

void PaintLyricsIcon(
		QPainter &p,
		const QPointF &c,
		qreal iconSz,
		const QColor &fg,
		const QColor &innerBg,
		bool active) {
	const auto u = iconSz / 24.;
	QPainterPath bubble;
	bubble.addRoundedRect(
		QRectF(c.x() - 7.8 * u, c.y() - 7.0 * u, 15.6 * u, 11.8 * u),
		3.2 * u,
		3.2 * u);
	QPainterPath tail;
	tail.moveTo(c.x() - 4.6 * u, c.y() + 4.2 * u);
	tail.lineTo(c.x() - 6.6 * u, c.y() + 7.6 * u);
	tail.lineTo(c.x() - 1.4 * u, c.y() + 4.4 * u);
	tail.closeSubpath();
	const auto path = bubble.united(tail);

	const auto strokeW = std::max<qreal>(1.35, 1.65 * u);
	p.save();
	if (active) {
		p.setPen(Qt::NoPen);
		p.setBrush(fg);
		p.drawPath(path);
		p.setPen(QPen(innerBg, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
	} else {
		p.setPen(QPen(fg, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
	}
	p.drawLine(
		QPointF(c.x() - 4.0 * u, c.y() - 2.8 * u),
		QPointF(c.x() + 4.0 * u, c.y() - 2.8 * u));
	p.drawLine(
		QPointF(c.x() - 4.0 * u, c.y() + 0.9 * u),
		QPointF(c.x() + 1.8 * u, c.y() + 0.9 * u));
	p.restore();
}

void PaintGoToMessageIcon(
		QPainter &p,
		const QPointF &c,
		qreal iconSz,
		const QColor &fg) {
	const auto u = iconSz / 24.;
	QPainterPath bubble;
	bubble.addRoundedRect(
		QRectF(c.x() - 7.8 * u, c.y() - 6.8 * u, 15.6 * u, 11.8 * u),
		3.2 * u,
		3.2 * u);
	QPainterPath tail;
	tail.moveTo(c.x() - 4.6 * u, c.y() + 4.2 * u);
	tail.lineTo(c.x() - 6.6 * u, c.y() + 7.6 * u);
	tail.lineTo(c.x() - 1.4 * u, c.y() + 4.4 * u);
	tail.closeSubpath();
	const auto path = bubble.united(tail);

	const auto strokeW = std::max<qreal>(1.35, 1.65 * u);
	p.save();
	p.setPen(QPen(fg, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
	p.drawPath(path);

	p.drawLine(
		QPointF(c.x() - 3.4 * u, c.y() - 0.9 * u),
		QPointF(c.x() + 3.4 * u, c.y() - 0.9 * u));
	QPainterPath chevron;
	chevron.moveTo(c.x() + 0.6 * u, c.y() - 3.5 * u);
	chevron.lineTo(c.x() + 3.4 * u, c.y() - 0.9 * u);
	chevron.lineTo(c.x() + 0.6 * u, c.y() + 1.7 * u);
	p.drawPath(chevron);
	p.restore();
}

} // namespace

// ============================================================================
// Lyrics Wallpaper Renderer (called directly inside SectionWidget::PaintBackground)
// ============================================================================
bool IsLyricsWallpaperActive() {
	const auto &st = GlobalState();
	return st.wallpaperEnabled || st.wallpaperAlpha() > 0.002;
}

void PaintAmbientBackdropSlice(
		QPainter &p,
		const QWidget *widget,
		const QRect &rect,
		bool blurred) {
	auto &st = GlobalState();
	const auto alpha = st.wallpaperAlpha();
	if (alpha <= 0.002 || !widget || rect.isEmpty()) {
		return;
	}
	st.registerTarget(const_cast<QWidget*>(widget));

	const auto topLevel = widget->window();
	const auto winSize = topLevel ? topLevel->size() : widget->size();
	if (winSize.isEmpty()) {
		return;
	}
	const auto origin = topLevel
		? widget->mapTo(topLevel, rect.topLeft())
		: rect.topLeft();

	const auto isLightBg = !st.ambientBackdrop.isNull()
		? st.backdropIsLight
		: !Window::Theme::IsNightMode();
	st.ensureAmbientFrame(isLightBg);

	p.save();
	p.setClipRect(rect, Qt::IntersectClip);
	p.setOpacity(p.opacity() * alpha);
	p.translate(rect.topLeft() - origin);

	const auto winRect = QRect(QPoint(0, 0), winSize);
	if (!st.ambientFrameCache.isNull()) {
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.drawPixmap(winRect, st.ambientFrameCache);
	}

	if (blurred) {
		p.fillRect(
			rect.translated(origin - rect.topLeft()),
			isLightBg ? QColor(250, 250, 252, 22) : QColor(8, 8, 12, 26));
	}
	p.restore();
}

void PaintLyricsWallpaper(QPainter &p, QWidget *widget, const QRect &clip) {
	auto &st = GlobalState();
	const auto alpha = st.wallpaperAlpha();
	if (alpha <= 0.002 || !widget) {
		return;
	}
	st.registerTarget(widget);

	const auto r = widget->rect();
	if (r.isEmpty()) {
		return;
	}

	// 1. Unified window-aligned living ambient backdrop (cached once per frame)
	PaintAmbientBackdropSlice(p, widget, clip, false);

	const auto isLightBg = !st.ambientBackdrop.isNull()
		? st.backdropIsLight
		: !Window::Theme::IsNightMode();
	const auto inkBase = isLightBg ? QColor(18, 18, 22) : QColor(255, 255, 255);

	p.save();
	p.setClipRect(clip);
	p.setOpacity(alpha);

	// 2. Left-aligned Apple Music–style karaoke lyrics behind the chat messages
	const auto padX = std::max(S(44), int(r.width() * 0.09));
	const auto topY = st::topBarHeight + S(18);
	const auto bottomY = r.height() - S(72);
	const auto vp = QRect(
		padX,
		topY,
		std::max(S(180), r.width() - padX * 2),
		std::max(S(140), bottomY - topY));

	st.ensureWallpaperLayout(vp.width(), vp.height());

	if (st.lyricsState == LyricsState::Loading && st.lyrics.empty()) {
		DrawPulsingDots(
			p,
			QPointF(vp.left() + S(32), vp.top() + vp.height() * 0.34),
			S(5),
			S(16),
			st.phaseSec,
			WithAlpha(inkBase, 190));
		p.restore();
		return;
	}

	if (st.lyrics.empty()) {
		p.setFont(st.wpPlainFont);
		p.setPen(WithAlpha(inkBase, 155));
		p.drawText(
			QRectF(vp.left(), vp.top() + vp.height() * 0.28, vp.width(), S(40)),
			Qt::AlignLeft | Qt::AlignVCenter,
			st.title.isEmpty() ? u"Текст песни не найден"_q : st.title);
		if (!st.artist.isEmpty()) {
			p.setFont(st.wpSubFont);
			p.setPen(WithAlpha(inkBase, 96));
			p.drawText(
				QRectF(vp.left(), vp.top() + vp.height() * 0.28 + S(38), vp.width(), S(28)),
				Qt::AlignLeft | Qt::AlignVCenter,
				st.artist);
		}
		p.restore();
		return;
	}

	p.setClipRect(vp, Qt::IntersectClip);
	p.setRenderHint(QPainter::TextAntialiasing, true);

	const auto isSynced = (st.lyricsState == LyricsState::Synced);
	const auto activeIdx = isSynced ? st.activeLineIndex() : -1;
	const auto leftX = qreal(vp.left() + S(8));
	const auto vpH = qreal(vp.height());
	const auto edgeFade = [&](qreal localCenterY) {
		const auto topFade = Clamp01(localCenterY / std::max(1.0, vpH * 0.14));
		const auto botFade = Clamp01((vpH - localCenterY) / std::max(1.0, vpH * 0.16));
		return std::min(topFade, botFade);
	};

	if (isSynced && activeIdx < 0 && st.isInstrumentalNow()) {
		DrawPulsingDots(
			p,
			QPointF(leftX + S(26), vp.top() + vpH * 0.24),
			S(5),
			S(16),
			st.phaseSec,
			WithAlpha(inkBase, 210));
	}

	for (const auto &entry : st.wpLines) {
		const auto localY = entry.top - st.wpScroll;
		if (localY + entry.height < -S(40) || localY > vpH + S(40)) {
			continue;
		}
		const auto fade = edgeFade(localY + entry.height * 0.5);
		if (fade <= 0.02) {
			continue;
		}
		const auto y = vp.top() + localY;
		const auto isActive = isSynced && (entry.index == activeIdx);
		const auto isPast = isSynced && (activeIdx >= 0 && entry.index < activeIdx);

		if (entry.empty) {
			if (isActive) {
				DrawPulsingDots(
					p,
					QPointF(leftX + S(26), y + entry.height * 0.5),
					S(5),
					S(16),
					st.phaseSec,
					WithAlpha(inkBase, int(210 * fade)));
			}
			continue;
		}

		if (!isSynced) {
			p.setFont(st.wpPlainFont);
			p.setPen(WithAlpha(inkBase, int(175 * fade)));
			for (const auto &sub : entry.subLines) {
				p.drawText(
					QRectF(leftX, y + sub.yOffset, vp.right() - leftX, sub.height),
					Qt::AlignLeft | Qt::AlignVCenter,
					sub.text);
			}
			continue;
		}

		const auto focus = Clamp01(entry.focus);
		const auto liftY = -S(3) * focus;
		const auto scale = 1.0 + 0.04 * focus;
		const auto anchorY = y + entry.height * 0.5 + liftY;

		p.save();
		if (scale > 1.001) {
			p.translate(leftX, anchorY);
			p.scale(scale, scale);
			p.translate(-leftX, -anchorY);
		}
		p.setFont(st.wpSyncedFont);

		const auto dimAlpha = isPast ? 78 : 96;
		const auto activeDimAlpha = int(std::round((dimAlpha + (126 - dimAlpha) * focus) * fade));
		const auto brightAlpha = int(std::round((dimAlpha + (245 - dimAlpha) * focus) * fade));
		const auto dimColor = WithAlpha(inkBase, activeDimAlpha);
		const auto brightColor = WithAlpha(inkBase, brightAlpha);

		if (isActive || focus > 0.01) {
			const auto prog = isActive
				? st.lineProgress(entry.index)
				: (isPast ? 1.0 : 0.0);
			for (const auto &sub : entry.subLines) {
				const auto span = std::max(0.001, sub.endRatio - sub.startRatio);
				const auto subProg = Clamp01((prog - sub.startRatio) / span);
				const auto subRect = QRectF(
					leftX,
					y + liftY + sub.yOffset,
					std::max(sub.width + S(8), qreal(vp.right() - leftX)),
					sub.height);
				if (subProg <= 0.002) {
					p.setPen(dimColor);
					p.drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter, sub.text);
				} else if (subProg >= 0.998) {
					p.setPen(brightColor);
					p.drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter, sub.text);
				} else {
					const auto feather = 0.14;
					const auto s1 = Clamp01(subProg - feather);
					const auto s2 = Clamp01(subProg + feather);
					QLinearGradient grad(leftX, 0., leftX + sub.width, 0.);
					grad.setColorAt(0., brightColor);
					grad.setColorAt(s1, brightColor);
					grad.setColorAt(s2, dimColor);
					grad.setColorAt(1., dimColor);
					p.setPen(QPen(QBrush(grad), 0.));
					p.drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter, sub.text);
				}
			}
		} else {
			p.setPen(dimColor);
			for (const auto &sub : entry.subLines) {
				p.drawText(
					QRectF(leftX, y + sub.yOffset, vp.right() - leftX, sub.height),
					Qt::AlignLeft | Qt::AlignVCenter,
					sub.text);
			}
		}
		p.restore();
	}
	p.restore();
}

// ============================================================================
// Mini Music Island Widget (borderless inside chat top bar, click = lyrics wallpaper)
// ============================================================================
struct Widget::Impl {
	class ControlIsland;
	class HoverFilter final : public QObject {
	public:
		explicit HoverFilter(Impl *impl) : _impl(impl) {}
		bool eventFilter(QObject *watched, QEvent *event) override {
			return _impl ? _impl->handleAppEvent(watched, event) : false;
		}
	private:
		Impl *_impl = nullptr;
	};

	const not_null<Window::SessionController*> controller;
	Widget *owner = nullptr;

	QRect anchorArea;
	int anchorTopY = 0;

	Ui::Animations::Simple appearAnim;
	Ui::Animations::Simple lineCrossfadeAnim;
	Ui::Animations::Simple volumeOverlayAnim;

	int lastLineIdx = -1;
	QString prevLineText;
	QString currLineText;

	base::Timer frameTimer;
	crl::time lastFrameMs = 0;
	crl::time lastWallpaperRepaintMs = 0;
	float64 smoothProg = 0.;

	std::shared_ptr<Data::DocumentMedia> coverMedia;
	QPointer<QNetworkReply> activeReply;
	int requestId = 0;
	base::unique_qptr<Ui::PopupMenu> contextMenu;
	base::unique_qptr<ControlIsland> controlIsland;
	std::unique_ptr<HoverFilter> hoverFilter;
	base::Timer controlHideTimer;
	base::Timer stopWallpaperGraceTimer;

	rpl::event_stream<> layoutChanges;
	base::Timer volumeHideTimer;
	float64 displayedVolume = 1.;
	bool volumeOverlayShown = false;
	bool leftPressed = false;

	QFont compactFont;

	Impl(not_null<Window::SessionController*> c, Widget *w);
	~Impl();

	[[nodiscard]] bool hasSyncedLyrics() const {
		const auto &st = GlobalState();
		return st.lyricsState == LyricsState::Synced && !st.lyrics.empty();
	}

	[[nodiscard]] QRect controlPillTargetRect() const {
		const auto parent = owner ? owner->parentWidget() : nullptr;
		if (!owner
			|| !parent
			|| anchorArea.isEmpty()
			|| !owner->isVisible()
			|| owner->width() < S(56)
			|| owner->height() < S(16)) {
			return QRect();
		}
		const auto pillW = S(224);
		const auto pillH = S(60);
		const auto islandR = owner->geometry();
		const auto minX = anchorArea.left() + S(8);
		const auto maxX = std::max(minX, anchorArea.right() - pillW - S(8));
		const auto x = std::clamp(islandR.center().x() - pillW / 2, minX, maxX);

		const auto barBottomY = (anchorTopY > 0)
			? (anchorArea.y() + anchorTopY)
			: islandR.bottom();
		const auto rawY = (anchorTopY > 0)
			? (barBottomY + S(4))
			: (islandR.bottom() + S(6));
		const auto maxY = std::max(0, parent->height() - pillH - S(8));
		const auto y = std::clamp(rawY, 0, maxY);
		return QRect(x, y, pillW, pillH);
	}

	[[nodiscard]] QRect hoverTriggerRect() const {
		if (!owner
			|| anchorArea.isEmpty()
			|| !owner->isVisible()
			|| owner->width() < S(56)
			|| owner->height() < S(16)) {
			return QRect();
		}
		const auto islandR = owner->geometry();
		const auto barBottomY = (anchorTopY > 0)
			? (anchorArea.y() + anchorTopY)
			: islandR.bottom();
		const auto trigW = std::max(islandR.width() + S(16), S(224));
		const auto minX = anchorArea.left() + S(8);
		const auto maxX = std::max(minX, anchorArea.right() - trigW - S(8));
		const auto x = std::clamp(islandR.center().x() - trigW / 2, minX, maxX);
		const auto top = islandR.top();
		const auto bottom = barBottomY + S(18);
		return QRect(x, top, trigW, std::max(S(16), bottom - top + 1));
	}

	[[nodiscard]] bool isInHoverGrace(QPoint mainWidgetPos) const {
		if (hoverTriggerRect().contains(mainWidgetPos)) {
			return true;
		}
		const auto target = controlPillTargetRect();
		if (!target.isEmpty()
			&& target.adjusted(-S(8), -S(6), S(8), S(8)).contains(mainWidgetPos)) {
			return true;
		}
		return false;
	}

	void showVolumeIndicator(float64 volume) {
		displayedVolume = Clamp01(volume);
		if (!volumeOverlayShown) {
			volumeOverlayShown = true;
			const auto from = Clamp01(volumeOverlayAnim.value(0.));
			volumeOverlayAnim.start(
				[this] { owner->update(); },
				from,
				1.,
				Maw::Motion::Enabled() ? 160 : 1,
				Maw::Motion::EffectsIn());
		} else {
			owner->update();
		}
		volumeHideTimer.callOnce(kVolumeHudHideDelayMs);
	}

	void hideVolumeIndicator() {
		if (!volumeOverlayShown) {
			return;
		}
		volumeOverlayShown = false;
		const auto from = Clamp01(volumeOverlayAnim.value(1.));
		volumeOverlayAnim.start(
			[this] { owner->update(); },
			from,
			0.,
			Maw::Motion::Enabled() ? 240 : 1,
			Maw::Motion::EffectsOut());
	}

	void updateGeometryNow();
	void syncFromPlayer(const Media::Player::TrackState &state);
	void showContextMenu(QPoint globalPos);
	void showControlIsland();
	void hideControlIsland(bool instant);
	bool handleAppEvent(QObject *watched, QEvent *event);

	void onFrame() {
		auto &st = GlobalState();
		const auto now = crl::now();
		if (QGuiApplication::applicationState() != Qt::ApplicationActive) {
			lastFrameMs = now;
			return;
		}
		if (!owner->isVisible() && st.wallpaperAlpha() <= 0.002) {
			lastFrameMs = now;
			return;
		}
		const auto dt = std::clamp(float64(now - lastFrameMs) / 1000., 0.004, 0.08);
		lastFrameMs = now;
		st.advanceClock(dt);
		if (st.wallpaperAlpha() > 0.002) {
			st.ambientFrameDirty = true;
		}

		int activeIdx = -1;
		if (hasSyncedLyrics()) {
			activeIdx = st.activeLineIndex();
			if (activeIdx != lastLineIdx) {
				prevLineText = currLineText;
				currLineText = (activeIdx >= 0 && activeIdx < int(st.lyrics.size()))
					? st.lyrics[activeIdx].text
					: QString();
				lastLineIdx = activeIdx;
				smoothProg = 0.;
				updateGeometryNow();
				lineCrossfadeAnim.start(
					[this] { owner->update(); },
					0.,
					1.,
					Maw::Motion::Enabled() ? 280 : 1,
					anim::easeOutCubic);
			}
			const auto targetProg = (activeIdx >= 0) ? st.lineProgress(activeIdx) : 0.;
			smoothProg += (targetProg - smoothProg) * (1. - std::exp(-dt * 14.));

			// Update smooth scroll for Lyrics Wallpaper
			if (st.wallpaperAlpha() > 0.002 && activeIdx >= 0 && !st.wpLines.empty()) {
				for (const auto &entry : st.wpLines) {
					if (entry.index == activeIdx) {
						const auto vpH = std::max(S(240), anchorArea.height() - st::topBarHeight - S(90));
						const auto anchorY = vpH * 0.34;
						const auto maxScroll = std::max<qreal>(0., st.wpTotalHeight - vpH * 0.50);
						st.wpTargetScroll = std::clamp<qreal>(
							entry.top + entry.height * 0.5 - anchorY,
							0.,
							maxScroll);
						break;
					}
				}
			}
		}

		if (st.wallpaperAlpha() > 0.002) {
			bool anyFocusMoving = false;
			const auto focusAlpha = 1. - std::exp(-dt * 9.5);
			for (auto &entry : st.wpLines) {
				const auto targetFocus = (entry.index == activeIdx) ? 1.0 : 0.0;
				const auto fDiff = targetFocus - entry.focus;
				if (std::abs(fDiff) > 0.003) {
					entry.focus += fDiff * focusAlpha;
					anyFocusMoving = true;
				} else {
					entry.focus = targetFocus;
				}
			}

			const auto diff = st.wpTargetScroll - st.wpScroll;
			const auto scrolling = std::abs(diff) > 0.25;
			if (scrolling) {
				st.wpScroll += diff * (1. - std::exp(-dt * 7.8));
			} else {
				st.wpScroll = st.wpTargetScroll;
			}

			const auto animating = scrolling
				|| anyFocusMoving
				|| st.wallpaperFadeAnim.animating()
				|| st.backdropCrossfadeAnim.animating();
			const auto repaintInterval = animating ? 33 : 50;
			if ((now - lastWallpaperRepaintMs) >= repaintInterval) {
				lastWallpaperRepaintMs = now;
				st.repaintTargets();
			}
		}
		if (owner->isVisible()) {
			owner->update();
		}
	}

	void syncFrameTimer() {
		const auto &st = GlobalState();
		const auto need = st.active && (st.playing || hasSyncedLyrics() || st.wallpaperAlpha() > 0.002);
		if (need && !frameTimer.isActive()) {
			lastFrameMs = crl::now();
			frameTimer.callEach(33);
		} else if (!need && frameTimer.isActive()) {
			frameTimer.cancel();
		}
	}

	void loadCover(DocumentData *doc) {
		auto &st = GlobalState();
		if (!doc) {
			st.cover = QPixmap();
			st.setAmbientCover(QImage());
			return;
		}
		coverMedia = doc->createMediaView();
		coverMedia->thumbnailWanted(Data::FileOrigin(st.contextId));
		const auto applyImg = [&](const QImage &img) {
			if (img.isNull()) {
				return false;
			}
			st.cover = QPixmap::fromImage(img);
			st.setAmbientCover(img);
			st.repaintTargets();
			owner->update();
			return true;
		};
		if (const auto thumb = coverMedia->thumbnail()) {
			if (applyImg(thumb->original())) {
				return;
			}
		}
		if (const auto inlineThumb = coverMedia->thumbnailInline()) {
			if (applyImg(inlineThumb->original())) {
				return;
			}
		}
		st.cover = QPixmap();
		st.setAmbientCover(QImage());
		fetchCoverOnline(st.docId, st.artist, st.title);
	}

	void fetchCoverOnline(DocumentId docId, const QString &artist, const QString &title) {
		if (!docId || title.trimmed().isEmpty()) {
			return;
		}
		static auto cache = std::map<DocumentId, QImage>();
		static auto failed = std::set<DocumentId>();
		if (const auto it = cache.find(docId); it != cache.end()) {
			auto &st = GlobalState();
			if (st.docId == docId && !it->second.isNull()) {
				st.cover = QPixmap::fromImage(it->second);
				st.setAmbientCover(it->second);
				st.repaintTargets();
				owner->update();
			}
			return;
		}
		if (failed.contains(docId)) {
			return;
		}
		const auto query = (artist.trimmed().isEmpty()
			? title.trimmed()
			: (artist.trimmed() + u" "_q + title.trimmed()));
		QUrl url(u"https://itunes.apple.com/search"_q);
		QUrlQuery q;
		q.addQueryItem(u"term"_q, query);
		q.addQueryItem(u"entity"_q, u"song"_q);
		q.addQueryItem(u"limit"_q, u"1"_q);
		url.setQuery(q);
		auto req = QNetworkRequest(url);
		req.setRawHeader("User-Agent", "MawGram/7.4");
		const auto reply = SharedNetworkManager()->get(req);
		QObject::connect(reply, &QNetworkReply::finished, owner, [this, reply, docId] {
			reply->deleteLater();
			if (reply->error() != QNetworkReply::NoError) {
				failed.insert(docId);
				return;
			}
			const auto doc = QJsonDocument::fromJson(reply->readAll());
			const auto results = doc.object().value(u"results"_q).toArray();
			if (results.isEmpty()) {
				failed.insert(docId);
				return;
			}
			auto artUrl = results.first().toObject().value(u"artworkUrl100"_q).toString();
			if (artUrl.isEmpty()) {
				failed.insert(docId);
				return;
			}
			artUrl.replace(u"100x100bb"_q, u"600x600bb"_q);
			const auto imgReply = SharedNetworkManager()->get(QNetworkRequest(QUrl(artUrl)));
			QObject::connect(imgReply, &QNetworkReply::finished, owner, [this, imgReply, docId] {
				imgReply->deleteLater();
				if (imgReply->error() != QNetworkReply::NoError) {
					failed.insert(docId);
					return;
				}
				const auto img = QImage::fromData(imgReply->readAll());
				if (img.isNull()) {
					failed.insert(docId);
					return;
				}
				if (cache.size() >= 64) {
					cache.clear();
				}
				cache[docId] = img;
				auto &st = GlobalState();
				if (st.docId == docId) {
					st.cover = QPixmap::fromImage(img);
					st.setAmbientCover(img);
					st.repaintTargets();
					owner->update();
				}
			});
		});
	}

	void finishLyrics(
			DocumentId docId,
			LyricsState state,
			std::vector<LyricLine> lines) {
		if (LyricsCache().size() >= kMaxLyricsCache) {
			LyricsCache().clear();
		}
		LyricsCache()[docId] = { .state = state, .lines = lines };
		auto &st = GlobalState();
		if (st.docId != docId) {
			return;
		}
		st.lyricsState = state;
		st.lyrics = std::move(lines);
		st.wpScroll = 0.;
		st.wpTargetScroll = 0.;
		lastLineIdx = -1;
		currLineText.clear();
		prevLineText.clear();
		smoothProg = 0.;
		updateGeometryNow();
		syncFrameTimer();
		st.repaintTargets();
		owner->update();
	}

	void startLyricsFetch(DocumentData *doc) {
		if (!doc) {
			return;
		}
		auto &st = GlobalState();
		const auto docId = doc->id;
		const auto it = LyricsCache().find(docId);
		if (it != LyricsCache().end()) {
			st.lyricsState = it->second.state;
			st.lyrics = it->second.lines;
			st.wpScroll = 0.;
			st.wpTargetScroll = 0.;
			lastLineIdx = -1;
			currLineText.clear();
			prevLineText.clear();
			smoothProg = 0.;
			updateGeometryNow();
			syncFrameTimer();
			st.repaintTargets();
			return;
		}
		if (const auto prev = base::take(activeReply)) {
			prev->abort();
		}
		const auto reqId = ++requestId;
		st.lyricsState = LyricsState::Loading;
		st.lyrics.clear();
		st.repaintTargets();

		const auto rawTitle = st.title.trimmed();
		const auto rawArtist = st.artist.trimmed();
		if (rawTitle.isEmpty()) {
			finishLyrics(docId, LyricsState::None, {});
			return;
		}

		const auto cleanTitle = CleanTrackName(rawTitle);
		const auto cleanArtist = CleanTrackName(rawArtist);
		const auto durationSec = int(st.durationMs / 1000);

		std::vector<std::pair<QUrl, bool>> urls;
		if (!rawArtist.isEmpty()) {
			QUrl u(u"https://lrclib.net/api/get"_q);
			QUrlQuery q;
			q.addQueryItem(u"track_name"_q, rawTitle);
			q.addQueryItem(u"artist_name"_q, rawArtist);
			if (durationSec > 0) {
				q.addQueryItem(u"duration"_q, QString::number(durationSec));
			}
			u.setQuery(q);
			urls.emplace_back(u, true);
		}
		{
			QUrl u(u"https://lrclib.net/api/search"_q);
			QUrlQuery q;
			q.addQueryItem(
				u"q"_q,
				rawArtist.isEmpty() ? rawTitle : (rawArtist + u" "_q + rawTitle));
			u.setQuery(q);
			urls.emplace_back(u, false);
		}
		if (cleanTitle != rawTitle || cleanArtist != rawArtist) {
			QUrl u(u"https://lrclib.net/api/search"_q);
			QUrlQuery q;
			q.addQueryItem(
				u"q"_q,
				cleanArtist.isEmpty()
					? cleanTitle
					: (cleanArtist + u" "_q + cleanTitle));
			u.setQuery(q);
			urls.emplace_back(u, false);
		}
		fetchLrclibStep(docId, reqId, std::move(urls), 0);
	}

	void fetchLrclibStep(
			DocumentId docId,
			int reqId,
			std::vector<std::pair<QUrl, bool>> urls,
			int index,
			int attempt = 0) {
		if (index >= int(urls.size())) {
			tryNetEase(docId, reqId);
			return;
		}
		QNetworkRequest request(urls[index].first);
		request.setHeader(QNetworkRequest::UserAgentHeader, u"MawGram"_q);
		const auto single = urls[index].second;
		if (const auto prev = base::take(activeReply)) {
			prev->abort();
		}
		const auto reply = SharedNetworkManager()->get(request);
		activeReply = reply;
		const auto weak = QPointer<Widget>(owner);
		QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
			reply->deleteLater();
			if (!weak
				|| reqId != weak->_impl->requestId
				|| reply->error() == QNetworkReply::OperationCanceledError) {
				return;
			}
			if (weak->_impl->activeReply == reply) {
				weak->_impl->activeReply = nullptr;
			}
			const auto status = reply->attribute(
				QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto failed = (status == 503 || status == 429 || status == 0)
				&& reply->error() != QNetworkReply::NoError;
			if (failed && attempt < 1) {
				crl::on_main(weak.data(), [=] {
					if (weak && reqId == weak->_impl->requestId) {
						weak->_impl->fetchLrclibStep(
							docId, reqId, urls, index, attempt + 1);
					}
				});
				return;
			}
			if (reply->error() == QNetworkReply::NoError) {
				const auto doc = QJsonDocument::fromJson(reply->readAll());
				const auto items = single
					? QJsonArray{ doc.object() }
					: doc.array();
				QString bestSynced;
				QString bestPlain;
				int bestDiff = 1000000;
				const auto targetSec = int(GlobalState().durationMs / 1000);
				for (const auto &entry : items) {
					const auto obj = entry.toObject();
					const auto synced = obj.value(u"syncedLyrics"_q).toString().trimmed();
					const auto plain = obj.value(u"plainLyrics"_q).toString().trimmed();
					const auto dur = int(obj.value(u"duration"_q).toDouble());
					const auto diff = (targetSec > 0 && dur > 0)
						? std::abs(dur - targetSec)
						: 0;
					if (!synced.isEmpty() && (bestSynced.isEmpty() || diff < bestDiff)) {
						bestSynced = synced;
						bestDiff = diff;
					} else if (bestSynced.isEmpty() && bestPlain.isEmpty() && !plain.isEmpty()) {
						bestPlain = plain;
					}
				}
				if (!bestSynced.isEmpty()) {
					auto parsed = ParseSyncedLyrics(bestSynced);
					if (!parsed.empty()) {
						weak->_impl->finishLyrics(
							docId,
							LyricsState::Synced,
							std::move(parsed));
						return;
					}
				}
				if (!bestPlain.isEmpty()) {
					auto lines = std::vector<LyricLine>();
					for (const auto &raw : bestPlain.split('\n')) {
						lines.push_back({ .time = -1, .text = raw.trimmed() });
					}
					weak->_impl->finishLyrics(
						docId,
						LyricsState::Plain,
						std::move(lines));
					return;
				}
			}
			weak->_impl->fetchLrclibStep(docId, reqId, urls, index + 1);
		});
	}

	void tryNetEase(DocumentId docId, int reqId) {
		const auto &st = GlobalState();
		const auto query = CleanTrackName(
			st.artist.isEmpty()
				? st.title
				: (st.artist + u" "_q + st.title));
		if (query.isEmpty()) {
			finishLyrics(docId, LyricsState::None, {});
			return;
		}
		QUrl u(u"https://music.163.com/api/search/get"_q);
		QUrlQuery q;
		q.addQueryItem(u"s"_q, query);
		q.addQueryItem(u"type"_q, u"1"_q);
		q.addQueryItem(u"limit"_q, u"5"_q);
		u.setQuery(q);
		QNetworkRequest request(u);
		request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
		const auto reply = SharedNetworkManager()->get(request);
		activeReply = reply;
		const auto weak = QPointer<Widget>(owner);
		QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
			reply->deleteLater();
			if (!weak
				|| reqId != weak->_impl->requestId
				|| reply->error() == QNetworkReply::OperationCanceledError) {
				return;
			}
			if (weak->_impl->activeReply == reply) {
				weak->_impl->activeReply = nullptr;
			}
			if (reply->error() == QNetworkReply::NoError) {
				const auto songs = QJsonDocument::fromJson(reply->readAll())
					.object()
					.value(u"result"_q).toObject()
					.value(u"songs"_q).toArray();
				qint64 bestId = 0;
				int bestDiff = 1000000;
				const auto targetMs = int(GlobalState().durationMs);
				for (const auto &entry : songs) {
					const auto song = entry.toObject();
					const auto id = qint64(song.value(u"id"_q).toDouble());
					const auto dur = song.value(u"duration"_q).toInt();
					const auto diff = (targetMs > 0 && dur > 0)
						? std::abs(dur - targetMs)
						: 0;
					if (id > 0 && (bestId == 0 || diff < bestDiff)) {
						bestId = id;
						bestDiff = diff;
					}
				}
				if (bestId > 0) {
					weak->_impl->fetchNetEaseLyric(docId, reqId, bestId);
					return;
				}
			}
			weak->_impl->finishLyrics(docId, LyricsState::None, {});
		});
	}

	void fetchNetEaseLyric(DocumentId docId, int reqId, qint64 songId) {
		QUrl u(u"https://music.163.com/api/song/lyric"_q);
		QUrlQuery q;
		q.addQueryItem(u"id"_q, QString::number(songId));
		q.addQueryItem(u"lv"_q, u"1"_q);
		u.setQuery(q);
		QNetworkRequest request(u);
		request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
		const auto reply = SharedNetworkManager()->get(request);
		activeReply = reply;
		const auto weak = QPointer<Widget>(owner);
		QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
			reply->deleteLater();
			if (!weak
				|| reqId != weak->_impl->requestId
				|| reply->error() == QNetworkReply::OperationCanceledError) {
				return;
			}
			if (weak->_impl->activeReply == reply) {
				weak->_impl->activeReply = nullptr;
			}
			if (reply->error() == QNetworkReply::NoError) {
				const auto lyric = QJsonDocument::fromJson(reply->readAll())
					.object()
					.value(u"lrc"_q).toObject()
					.value(u"lyric"_q).toString().trimmed();
				if (!lyric.isEmpty()) {
					auto parsed = ParseSyncedLyrics(lyric);
					if (!parsed.empty()) {
						weak->_impl->finishLyrics(
							docId,
							LyricsState::Synced,
							std::move(parsed));
						return;
					}
				}
			}
			weak->_impl->finishLyrics(docId, LyricsState::None, {});
		});
	}

};

class Widget::Impl::ControlIsland final
	: public Ui::RpWidget
	, public Ui::AbstractTooltipShower {
public:
	explicit ControlIsland(QWidget *parent, Impl *impl)
	: Ui::RpWidget(parent)
	, _impl(impl) {
		setAttribute(Qt::WA_TranslucentBackground, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setMouseTracking(true);
		hide();
	}

	[[nodiscard]] bool isRevealed() const {
		return _shown;
	}

	void updateGeometryForSlide() {
		if (!_impl) {
			return;
		}
		const auto target = _impl->controlPillTargetRect();
		if (target.isEmpty()) {
			return;
		}
		const auto margin = S(6);
		const auto slide = _slideAnim.value(_shown ? 1. : 0.);
		const auto yOff = int(std::round((1. - slide) * -S(6)));
		setGeometry(
			target.x() - margin,
			target.y() - margin + yOff,
			target.width() + margin * 2,
			target.height() + margin * 2);
	}

	void setRevealed(bool revealed, bool instant = false) {
		if (revealed == _shown && (!instant || isHidden() == !revealed)) {
			if (revealed && isVisible()) {
				updateGeometryForSlide();
			}
			return;
		}
		_shown = revealed;
		if (revealed) {
			setAttribute(Qt::WA_TransparentForMouseEvents, false);
			const auto opFrom = Clamp01(_opacityAnim.value(0.));
			const auto slFrom = _slideAnim.value(0.);
			updateGeometryForSlide();
			show();
			raise();
			if (instant || !Maw::Motion::Enabled()) {
				_opacityAnim.stop();
				_slideAnim.stop();
				updateGeometryForSlide();
				update();
			} else {
				_opacityAnim.start(
					[this] { update(); },
					opFrom,
					1.,
					Maw::Motion::Duration(180),
					Maw::Motion::EffectsIn());
				_slideAnim.start(
					[this] {
						updateGeometryForSlide();
						update();
					},
					slFrom,
					1.,
					Maw::Motion::Duration(220),
					Maw::Motion::SpatialFast());
			}
		} else {
			setAttribute(Qt::WA_TransparentForMouseEvents, true);
			_hovered = -1;
			_pressed = -1;
			for (auto &anim : _hoverAnims) {
				anim.stop();
			}
			setCursor(style::cur_default);
			Ui::Tooltip::Hide();
			if (instant || !Maw::Motion::Enabled()) {
				_opacityAnim.stop();
				_slideAnim.stop();
				hide();
				return;
			}
			const auto opFrom = Clamp01(_opacityAnim.value(1.));
			const auto slFrom = _slideAnim.value(1.);
			_opacityAnim.start(
				[this] {
					update();
					if (!_opacityAnim.animating() && !_shown) {
						hide();
					}
				},
				opFrom,
				0.,
				Maw::Motion::Duration(130),
				Maw::Motion::EffectsOut());
			_slideAnim.start(
				[this] { updateGeometryForSlide(); },
				slFrom,
				0.,
				Maw::Motion::Duration(130),
				Maw::Motion::EffectsOut());
		}
	}

	QString tooltipText() const override {
		if (_hovered < 0 || _hovered >= 5) {
			return QString();
		}
		const auto &st = GlobalState();
		switch (ControlButton(_hovered)) {
		case ControlButton::Previous:
			return u"Предыдущий трек"_q;
		case ControlButton::PlayPause:
			return st.playing ? u"Пауза"_q : u"Воспроизвести"_q;
		case ControlButton::Next:
			return u"Следующий трек"_q;
		case ControlButton::Lyrics:
			return st.wallpaperEnabled
				? u"Выключить обои с текстом"_q
				: u"Включить обои с текстом"_q;
		case ControlButton::GoToMessage:
			return u"Перейти к сообщению"_q;
		}
		return QString();
	}

	QPoint tooltipPos() const override {
		return QCursor::pos();
	}

	bool tooltipWindowActive() const override {
		return isVisible()
			&& Ui::AppInFocus()
			&& Ui::InFocusChain(window())
			&& !QApplication::activePopupWidget();
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		const auto opacity = Clamp01(_opacityAnim.value(_shown ? 1. : 0.));
		if (opacity <= 0.001) {
			return;
		}
		QPainter p(this);
		auto hq = PainterHighQualityEnabler(p);
		p.setOpacity(opacity);

		const auto dark = Window::Theme::IsNightMode();
		const auto isGlass = Maw::Glass::Enabled();
		const auto isMd3e = Maw::Glass::Md3ExpressiveMode();
		const auto isBaseMd3 = Maw::Glass::BaseMd3Mode();
		const auto &st = GlobalState();
		const auto wpAlpha = st.wallpaperAlpha();

		const auto pill = QRectF(pillRect());
		if (pill.isEmpty()) {
			return;
		}
		const auto radius = isGlass
			? std::min<qreal>(S(20), std::max<qreal>(S(16), Maw::Glass::CornerRadius()))
			: isMd3e
			? float64(S(20))
			: isBaseMd3
			? std::min<qreal>(S(20), float64(st::exdTopBarPlaqueRadius))
			: float64(S(16));

		// Elevation shadow
		const auto shadowBase = isGlass
			? QColor(0, 0, 0, dark ? 34 : 18)
			: isMd3e
			? QColor(0, 0, 0, dark ? 44 : 22)
			: isBaseMd3
			? QColor(0, 0, 0, dark ? 38 : 20)
			: WithAlpha(st::shadowFg->c, dark ? 52 : 26);
		for (int i = 3; i >= 1; --i) {
			const auto expand = qreal(i) * S(1);
			const auto sr = pill.adjusted(
				-expand,
				-expand * 0.5 + S(2),
				expand,
				expand + S(2));
			const auto srRadius = radius + expand;
			auto sc = shadowBase;
			sc.setAlpha(std::max(1, shadowBase.alpha() * (4 - i) / 6));
			p.setPen(Qt::NoPen);
			p.setBrush(sc);
			p.drawRoundedRect(sr, srRadius, srRadius);
		}

		// Surface fill & outer border across all 4 MawGram modes
		if (isGlass) {
			Maw::Glass::PaintGlassPanel(
				p,
				this,
				pill,
				radius,
				Maw::Glass::UnifiedBackground()
					? -1.
					: std::max(0.58, Maw::Glass::PanelOpacity() / 100.),
				QColor(),
				true);
		} else if (isMd3e) {
			const auto pal = style::CurrentMd3Palette(dark);
			p.setPen(Qt::NoPen);
			p.setBrush(pal.surfaceContainerHighest);
			p.drawRoundedRect(pill, radius, radius);
		} else if (isBaseMd3) {
			Maw::Glass::PaintGlassPanel(
				p,
				this,
				pill,
				radius,
				-1.,
				QColor(),
				true);
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(st::menuBg->c);
			p.drawRoundedRect(pill, radius, radius);
			p.setPen(QPen(WithAlpha(st::shadowFg->c, 90), 1.));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
		}

		const auto pal = style::CurrentMd3Palette(dark);
		const auto accent = isMd3e
			? pal.primary
			: ((isGlass || isBaseMd3)
				? Maw::Glass::AccentColor()
				: st::windowActiveTextFg->c);
		const auto wpInk = (!st.ambientBackdrop.isNull()
			? (st.backdropIsLight ? QColor(18, 18, 22) : QColor(255, 255, 255))
			: (dark ? QColor(255, 255, 255) : QColor(18, 18, 22)));
		const auto fgNormal = isGlass
			? Blend(st::windowFg->c, wpInk, wpAlpha)
			: st::windowFg->c;
		const auto baseSurface = dark ? QColor(20, 19, 25) : QColor(246, 244, 250);
		const auto surfaceBaseMd3 = Maw::Glass::BlendColors(
			baseSurface,
			accent,
			dark ? 0.11 : 0.07);

		for (int idx = 0; idx < 5; ++idx) {
			const auto btnR = buttonRect(idx);
			const auto enabled = isButtonEnabled(idx);
			const auto hoverT = enabled
				? Clamp01(_hoverAnims[idx].value(_hovered == idx ? 1. : 0.))
				: 0.;
			const auto pressed = enabled && (_pressed == idx);

			if (idx == int(ControlButton::PlayPause)) {
				const auto playBase = isGlass
					? WithAlpha(accent, dark ? 34 : 24)
					: isMd3e
					? pal.secondaryContainer
					: isBaseMd3
					? WithAlpha(accent, dark ? 36 : 26)
					: WithAlpha(st::windowActiveTextFg->c, dark ? 26 : 18);
				p.setPen(Qt::NoPen);
				p.setBrush(playBase);
				p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
			}

			if (idx == int(ControlButton::Lyrics) && st.wallpaperEnabled) {
				if (isGlass) {
					Maw::Glass::PaintGlassPill(
						p,
						btnR,
						btnR.height() / 2.,
						accent,
						0.92,
						true,
						Maw::Glass::BorderEnabled());
				} else if (isMd3e) {
					p.setPen(Qt::NoPen);
					p.setBrush(pal.primaryContainer);
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				} else if (isBaseMd3) {
					p.setPen(Qt::NoPen);
					p.setBrush(WithAlpha(accent, dark ? 64 : 46));
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				} else {
					p.setPen(Qt::NoPen);
					p.setBrush(WithAlpha(st::windowActiveTextFg->c, dark ? 44 : 30));
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				}
			}

			if (hoverT > 0.005) {
				if (isGlass) {
					Maw::Glass::PaintGlassPill(
						p,
						btnR,
						btnR.height() / 2.,
						accent,
						hoverT,
						false,
						false);
				} else if (isMd3e) {
					p.setPen(Qt::NoPen);
					p.setBrush(WithAlpha(pal.primary, int((dark ? 36 : 26) * hoverT)));
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				} else if (isBaseMd3) {
					p.setPen(Qt::NoPen);
					p.setBrush(WithAlpha(accent, int((dark ? 42 : 30) * hoverT)));
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				} else {
					p.setPen(Qt::NoPen);
					p.setBrush(WithAlpha(st::windowBgOver->c, int(220 * hoverT)));
					p.drawRoundedRect(btnR, btnR.height() / 2., btnR.height() / 2.);
				}
			}

			QColor fg = fgNormal;
			QColor innerBg = st::menuBg->c;
			if (!enabled) {
				fg = WithAlpha(fgNormal, 87);
			} else if (idx == int(ControlButton::Lyrics) && st.wallpaperEnabled) {
				if (isGlass) {
					fg = accent;
					innerBg = Blend(fgNormal, accent, 0.2);
				} else if (isMd3e) {
					fg = pal.onPrimaryContainer;
					innerBg = pal.primaryContainer;
				} else if (isBaseMd3) {
					fg = accent;
					innerBg = surfaceBaseMd3;
				} else {
					fg = st::windowActiveTextFg->c;
					innerBg = st::menuBg->c;
				}
			}

			if (pressed) {
				p.save();
				p.translate(btnR.center());
				p.scale(0.92, 0.92);
				p.translate(-btnR.center());
			}
			const auto iconSz = qreal(S(16));
			switch (ControlButton(idx)) {
			case ControlButton::Previous:
				PaintPrevIcon(p, btnR.center(), iconSz, fg);
				break;
			case ControlButton::PlayPause:
				PaintPlayPauseIcon(p, btnR.center(), iconSz, fg, st.playing);
				break;
			case ControlButton::Next:
				PaintNextIcon(p, btnR.center(), iconSz, fg);
				break;
			case ControlButton::Lyrics:
				PaintLyricsIcon(p, btnR.center(), iconSz, fg, innerBg, st.wallpaperEnabled);
				break;
			case ControlButton::GoToMessage:
				PaintGoToMessageIcon(p, btnR.center(), iconSz, fg);
				break;
			}
			if (pressed) {
				p.restore();
			}
		}

		// Slim interactive seek bar underneath the control buttons.
		const auto durMs = st.durationMs;
		const auto curMs = _seeking
			? crl::time(std::round(_seekValue * double(durMs)))
			: std::clamp(st.currentTimeMs(), crl::time(0), durMs);
		const auto prog = (durMs > 0)
			? Clamp01(_seeking ? _seekValue : (double(curMs) / double(durMs)))
			: 0.;
		const auto trackR = seekTrackRect();
		const auto barActive = _seeking || _seekHovered;
		const auto trackH = qreal(barActive ? S(4) : S(3));
		const auto lineR = QRectF(
			trackR.left(),
			trackR.center().y() - trackH * 0.5,
			trackR.width(),
			trackH);

		auto timeFont = _impl ? _impl->compactFont : p.font();
		timeFont.setPixelSize(std::max(10, S(10)));
		p.setFont(timeFont);
		const auto formatClock = [](crl::time ms) {
			const auto s = std::max<crl::time>(0, ms) / 1000;
			return u"%1:%2"_q.arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
		};
		const auto leftLabel = (durMs > 0) ? formatClock(curMs) : u"0:00"_q;
		const auto rightLabel = (durMs > 0) ? formatClock(durMs) : u"--:--"_q;
		const auto labelColor = WithAlpha(fgNormal, barActive ? 205 : 135);
		p.setPen(labelColor);
		p.drawText(
			QRectF(pill.left() + S(10), trackR.top(), S(34), trackR.height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			leftLabel);
		p.drawText(
			QRectF(pill.right() - S(44), trackR.top(), S(34), trackR.height()),
			Qt::AlignRight | Qt::AlignVCenter,
			rightLabel);

		p.setPen(Qt::NoPen);
		p.setBrush(WithAlpha(fgNormal, dark ? 44 : 28));
		p.drawRoundedRect(lineR, trackH * 0.5, trackH * 0.5);
		if (prog > 0.002) {
			const auto fillW = std::max(trackH, lineR.width() * prog);
			p.setBrush(accent);
			p.drawRoundedRect(
				QRectF(lineR.left(), lineR.top(), fillW, trackH),
				trackH * 0.5,
				trackH * 0.5);
		}
		if (durMs > 0) {
			const auto thumbX = lineR.left() + lineR.width() * prog;
			const auto thumbR = qreal(_seeking ? S(5) : (_seekHovered ? S(4.5) : S(3.5)));
			if (barActive) {
				p.setBrush(WithAlpha(accent, 60));
				p.drawEllipse(QPointF(thumbX, lineR.center().y()), thumbR + S(2.5), thumbR + S(2.5));
			}
			p.setBrush(accent);
			p.drawEllipse(QPointF(thumbX, lineR.center().y()), thumbR, thumbR);
		}
	}

	void mouseMoveEvent(QMouseEvent *e) override {
		if (_seeking) {
			_seekValue = seekProgressAt(e->pos().x());
			update();
			e->accept();
			return;
		}
		const auto overSeek = (GlobalState().durationMs > 0)
			&& seekHitRect().contains(e->pos());
		if (overSeek != _seekHovered) {
			_seekHovered = overSeek;
			if (overSeek) {
				_hovered = -1;
				Ui::Tooltip::Hide();
				setCursor(style::cur_pointer);
			}
			update();
		}
		const auto idx = overSeek ? -1 : hitTest(e->pos());
		if (idx != _hovered) {
			const auto old = _hovered;
			_hovered = idx;
			if (old >= 0) {
				_hoverAnims[old].start(
					[this] { update(); },
					Clamp01(_hoverAnims[old].value(1.)),
					0.,
					Maw::Motion::Duration(140),
					Maw::Motion::EffectsOut());
			}
			if (_hovered >= 0 && isButtonEnabled(_hovered)) {
				_hoverAnims[_hovered].start(
					[this] { update(); },
					Clamp01(_hoverAnims[_hovered].value(0.)),
					1.,
					Maw::Motion::Duration(140),
					Maw::Motion::EffectsIn());
			}
			setCursor((_seekHovered || (_hovered >= 0 && isButtonEnabled(_hovered)))
				? style::cur_pointer
				: style::cur_default);
			Ui::Tooltip::Hide();
			if (_hovered >= 0) {
				Ui::Tooltip::Show(kTooltipDelayMs, this);
			}
			update();
		}
		Ui::RpWidget::mouseMoveEvent(e);
	}

	void mousePressEvent(QMouseEvent *e) override {
		if (e->button() == Qt::LeftButton) {
			if (GlobalState().active
				&& GlobalState().durationMs > 0
				&& seekHitRect().contains(e->pos())) {
				_seeking = true;
				_seekValue = seekProgressAt(e->pos().x());
				Media::Player::instance()->startSeeking(kAudioType);
				Ui::Tooltip::Hide();
				update();
				e->accept();
				return;
			}
			const auto idx = hitTest(e->pos());
			if (idx >= 0 && isButtonEnabled(idx)) {
				_pressed = idx;
				Ui::Tooltip::Hide();
				update();
			}
			e->accept();
			return;
		}
		Ui::RpWidget::mousePressEvent(e);
	}

	void mouseReleaseEvent(QMouseEvent *e) override {
		if (e->button() == Qt::LeftButton) {
			if (_seeking) {
				_seeking = false;
				const auto target = Clamp01(seekProgressAt(e->pos().x()));
				_seekValue = target;
				Media::Player::instance()->finishSeeking(kAudioType, target);
				auto &st = GlobalState();
				if (st.durationMs > 0) {
					st.syncReportedTime(
						crl::time(std::round(target * double(st.durationMs))),
						st.playing);
				}
				update();
				e->accept();
				return;
			}
			const auto pressed = _pressed;
			_pressed = -1;
			const auto idx = hitTest(e->pos());
			if (pressed >= 0 && pressed == idx && isButtonEnabled(idx)) {
				triggerButton(idx);
			}
			update();
			e->accept();
			return;
		}
		Ui::RpWidget::mouseReleaseEvent(e);
	}

	void leaveEventHook(QEvent *e) override {
		Ui::RpWidget::leaveEventHook(e);
		if (_hovered >= 0) {
			const auto old = _hovered;
			_hovered = -1;
			_hoverAnims[old].start(
				[this] { update(); },
				Clamp01(_hoverAnims[old].value(1.)),
				0.,
				Maw::Motion::Duration(140),
				Maw::Motion::EffectsOut());
			setCursor(style::cur_default);
			update();
		}
		_pressed = -1;
		_seekHovered = false;
		Ui::Tooltip::Hide();
		if (_impl && _shown) {
			if (const auto parent = parentWidget()) {
				const auto localPos = parent->mapFromGlobal(QCursor::pos());
				if (!_impl->isInHoverGrace(localPos)
					&& !_impl->controlHideTimer.isActive()) {
					_impl->controlHideTimer.callOnce(kHoverHideDelayMs);
				}
			}
		}
	}

	void hideEvent(QHideEvent *e) override {
		Ui::Tooltip::Hide();
		Ui::RpWidget::hideEvent(e);
	}

private:
	[[nodiscard]] QRect pillRect() const {
		const auto margin = S(6);
		return QRect(margin, margin, width() - margin * 2, height() - margin * 2);
	}

	[[nodiscard]] QRectF buttonRect(int idx) const {
		const auto pill = QRectF(pillRect());
		const auto btnSz = S(32);
		const auto gap = S(6);
		const auto totalW = 5 * btnSz + 4 * gap;
		const auto startX = pill.left() + (pill.width() - totalW) * 0.5;
		return QRectF(
			startX + idx * (btnSz + gap),
			pill.top() + S(5),
			btnSz,
			btnSz);
	}

	[[nodiscard]] QRectF seekTrackRect() const {
		const auto pill = QRectF(pillRect());
		const auto sidePad = S(44);
		const auto y = pill.top() + S(40);
		const auto h = qreal(S(14));
		return QRectF(
			pill.left() + sidePad,
			y,
			std::max<qreal>(S(40), pill.width() - sidePad * 2.),
			h);
	}

	[[nodiscard]] QRectF seekHitRect() const {
		return seekTrackRect().adjusted(-S(6), -S(3), S(6), S(3));
	}

	[[nodiscard]] float64 seekProgressAt(int x) const {
		const auto tr = seekTrackRect();
		if (tr.width() <= 0.) {
			return 0.;
		}
		return Clamp01((double(x) - tr.left()) / tr.width());
	}

	[[nodiscard]] int hitTest(QPoint pos) const {
		for (int i = 0; i < 5; ++i) {
			if (buttonRect(i).contains(pos)) {
				return i;
			}
		}
		return -1;
	}

	[[nodiscard]] bool isButtonEnabled(int idx) const {
		const auto &st = GlobalState();
		if (!st.active || !_impl) {
			return false;
		}
		switch (ControlButton(idx)) {
		case ControlButton::Previous:
			return st.hasPrevious;
		case ControlButton::PlayPause:
			return true;
		case ControlButton::Next:
			return st.hasNext;
		case ControlButton::Lyrics:
			return true;
		case ControlButton::GoToMessage:
			return st.contextId
				&& (_impl->controller->session().data().message(st.contextId) != nullptr);
		}
		return false;
	}

	void triggerButton(int idx) {
		if (!_impl) {
			return;
		}
		auto &st = GlobalState();
		switch (ControlButton(idx)) {
		case ControlButton::Previous:
			Media::Player::instance()->previous(kAudioType);
			break;
		case ControlButton::PlayPause:
			Media::Player::instance()->playPause(kAudioType);
			break;
		case ControlButton::Next:
			Media::Player::instance()->next(kAudioType);
			break;
		case ControlButton::Lyrics:
			st.setWallpaperEnabled(!st.wallpaperEnabled);
			_impl->syncFrameTimer();
			if (_impl->owner) {
				_impl->owner->update();
			}
			update();
			break;
		case ControlButton::GoToMessage:
			if (st.contextId) {
				if (const auto item = _impl->controller->session().data().message(st.contextId)) {
					_impl->controller->showMessage(item);
				}
			}
			break;
		}
	}

	Impl *_impl = nullptr;
	int _hovered = -1;
	int _pressed = -1;
	bool _shown = false;
	bool _seekHovered = false;
	bool _seeking = false;
	float64 _seekValue = 0.;
	Ui::Animations::Simple _opacityAnim;
	Ui::Animations::Simple _slideAnim;
	std::array<Ui::Animations::Simple, 5> _hoverAnims;
};

Widget::Impl::Impl(not_null<Window::SessionController*> c, Widget *w)
: controller(c)
, owner(w)
, frameTimer([this] { onFrame(); })
, controlHideTimer([this] { hideControlIsland(false); })
, stopWallpaperGraceTimer([this] {
	auto &st = GlobalState();
	if (!st.active && st.wallpaperEnabled) {
		st.setWallpaperEnabled(false);
		syncFrameTimer();
	}
})
, volumeHideTimer([this] { hideVolumeIndicator(); }) {
	const auto baseFamily = style::font(S(13), 0, 0)->f.family();
	compactFont = QFont(baseFamily);
	compactFont.setPixelSize(S(13));
	compactFont.setWeight(QFont::Medium);

	hoverFilter = std::make_unique<HoverFilter>(this);
	if (const auto app = QApplication::instance()) {
		app->installEventFilter(hoverFilter.get());
	}
}

Widget::Impl::~Impl() {
	if (const auto app = QApplication::instance(); app && hoverFilter) {
		app->removeEventFilter(hoverFilter.get());
	}
	controlHideTimer.cancel();
	stopWallpaperGraceTimer.cancel();
	volumeHideTimer.cancel();
	if (controlIsland) {
		controlIsland->hide();
		controlIsland.reset();
	}
}

void Widget::Impl::updateGeometryNow() {
	if (anchorArea.isEmpty()) {
		leftPressed = false;
		if (controlIsland && controlIsland->isVisible()) {
			hideControlIsland(true);
		}
		if (owner->isVisible()) {
			owner->hide();
		}
		return;
	}
	const auto &st = GlobalState();
	const auto anchorW = anchorArea.width();
	const auto hasTopBar = (anchorTopY > 0);
	auto logicalLeftSafe = hasTopBar ? S(188) : S(16);
	auto logicalRightSafe = hasTopBar ? S(140) : S(16);
	if (hasTopBar) {
		auto &entries = TopBarInsets();
		entries.erase(
			std::remove_if(entries.begin(), entries.end(), [](const TopBarInsetEntry &e) {
				return !e.bar;
			}),
			entries.end());
		const auto parent = owner->parentWidget();
		const auto win = owner->window();
		for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
			if (TopBarMatchesAnchor(it->bar.data(), parent, win, anchorArea)) {
				logicalLeftSafe = std::max(S(16), it->leftTaken + S(4));
				logicalRightSafe = std::max(S(16), it->rightTaken + S(8));
				break;
			}
		}
	}
	const auto rtl = style::RightToLeft();
	const auto physLeftSafe = rtl ? logicalRightSafe : logicalLeftSafe;
	const auto physRightSafe = rtl ? logicalLeftSafe : logicalRightSafe;
	const auto avail = std::max(0, anchorW - physLeftSafe - physRightSafe);
	const auto canShow = (avail >= S(140));
	const auto maxW = std::min(S(420), avail);
	const auto minW = std::min(S(140), maxW);

	const auto displayText = (hasSyncedLyrics() && !currLineText.isEmpty())
		? currLineText
		: st.title;
	const auto textW = int(std::ceil(
		QFontMetricsF(compactFont).horizontalAdvance(displayText)));
	const auto desiredW = S(22) + S(8) + textW + S(12) + S(18) + S(12);
	const auto w = canShow ? std::clamp(desiredW, minW, maxW) : 0;
	const auto h = canShow ? S(32) : 0;

	const auto topBarH = hasTopBar ? st::topBarHeight : S(48);
	const auto centeredX = anchorArea.x() + (anchorW - w) / 2;
	const auto minX = anchorArea.x() + physLeftSafe;
	const auto maxX = std::max(
		minX,
		anchorArea.x() + anchorW - physRightSafe - w);
	const auto x = canShow ? std::clamp(centeredX, minX, maxX) : centeredX;
	const auto y = anchorArea.y() + (topBarH - h) / 2;

	const auto nextGeom = QRect(x, y, w, h);
	const auto geomChanged = (owner->geometry() != nextGeom);
	if (geomChanged) {
		owner->setGeometry(nextGeom);
	}
	if (!canShow) {
		leftPressed = false;
		hideControlIsland(true);
		if (owner->isVisible()) {
			owner->hide();
		} else if (geomChanged && st.active) {
			GlobalLayoutChanges().fire({});
		}
		return;
	}
	if (st.active && !owner->isVisible()) {
		owner->show();
		owner->raise();
	} else if (geomChanged && st.active && owner->isVisible()) {
		GlobalLayoutChanges().fire({});
	}
	if (controlIsland && controlIsland->isVisible()) {
		controlIsland->updateGeometryForSlide();
	}
}

void Widget::Impl::syncFromPlayer(const Media::Player::TrackState &state) {
	auto &st = GlobalState();
	const auto enabled = Enabled();
	const auto audioId = state.id;
	const auto hasTrack = enabled
		&& audioId
		&& (audioId.type() == kAudioType)
		&& !Media::Player::IsStoppedOrStopping(state.state);

	if (!hasTrack) {
		if (st.active) {
			st.active = false;
			if (st.wallpaperEnabled) {
				// Grace period so brief Stopped state during Next/Prev/auto-advance
				// does NOT turn off fullscreen lyrics mode.
				stopWallpaperGraceTimer.callOnce(650);
			}
			syncFrameTimer();
			volumeHideTimer.cancel();
			volumeOverlayShown = false;
			volumeOverlayAnim.stop();
			leftPressed = false;
			hideControlIsland(true);
			appearAnim.start(
				[this] {
					owner->update();
					if (!appearAnim.animating() && !GlobalState().active) {
						owner->hide();
						layoutChanges.fire({});
						GlobalLayoutChanges().fire({});
					}
				},
				appearAnim.value(1.),
				0.,
				Maw::Motion::Enabled() ? 220 : 1,
				anim::easeOutCubic);
		}
		return;
	}

	stopWallpaperGraceTimer.cancel();
	const auto doc = audioId.audio();
	const auto newDocId = doc ? doc->id : DocumentId(0);
	const auto trackChanged = (newDocId != st.docId)
		|| (audioId.contextId() != st.contextId);

	st.contextId = audioId.contextId();
	st.playing = !Media::Player::IsPausedOrPausing(state.state)
		&& !Media::Player::IsStoppedOrStopping(state.state);
	if (state.frequency > 0 && state.length > 0) {
		const auto durMs = crl::time(
			(int64(state.length) * 1000) / state.frequency);
		const auto posMs = crl::time(
			(int64(state.position) * 1000) / state.frequency);
		st.durationMs = durMs;
		if (trackChanged) {
			st.clockInitialized = false;
		}
		st.syncReportedTime(posMs, st.playing);
	}
	st.hasPrevious = Media::Player::instance()->previousAvailable(kAudioType);
	st.hasNext = Media::Player::instance()->nextAvailable(kAudioType);

	if (trackChanged) {
		st.docId = newDocId;
		QString title;
		QString artist;
		if (doc) {
			if (const auto song = doc->song()) {
				title = song->title.trimmed();
				artist = song->performer.trimmed();
			}
			if (title.isEmpty()) {
				title = doc->filename().trimmed();
				const auto dot = title.lastIndexOf('.');
				if (dot > 0) {
					title = title.left(dot);
				}
			}
		}
		st.title = title.isEmpty() ? u"Audio"_q : title;
		st.artist = artist;
		lastLineIdx = -1;
		currLineText.clear();
		prevLineText.clear();
		smoothProg = 0.;
		loadCover(doc);
		startLyricsFetch(doc);
		updateGeometryNow();
	} else if (st.cover.isNull() && coverMedia) {
		if (const auto thumb = coverMedia->thumbnail()) {
			const auto img = thumb->original();
			if (!img.isNull()) {
				st.cover = QPixmap::fromImage(img);
				st.setAmbientCover(img);
				st.repaintTargets();
			}
		}
	}

	if (!st.active) {
		st.active = true;
		updateGeometryNow();
		if (owner->isVisible()) {
			owner->raise();
			appearAnim.start(
				[this] { owner->update(); },
				0.,
				1.,
				Maw::Motion::Enabled() ? 240 : 1,
				anim::easeOutCubic);
			layoutChanges.fire({});
			GlobalLayoutChanges().fire({});
		} else {
			appearAnim.stop();
		}
	}
	syncFrameTimer();
	owner->update();
	if (controlIsland && controlIsland->isVisible()) {
		controlIsland->update();
	}
}

void Widget::Impl::showContextMenu(QPoint globalPos) {
	leftPressed = false;
	hideControlIsland(true);
	auto &st = GlobalState();
	contextMenu = base::make_unique_q<Ui::PopupMenu>(
		owner,
		st::popupMenuWithIcons);
	contextMenu->addAction(
		st.playing ? u"Пауза"_q : u"Воспроизвести"_q,
		[] { Media::Player::instance()->playPause(kAudioType); },
		&st::menuIconSoundSelect);
	if (st.hasPrevious) {
		contextMenu->addAction(
			u"Предыдущий трек"_q,
			[] { Media::Player::instance()->previous(kAudioType); },
			&st::menuIconSoundSelect);
	}
	if (st.hasNext) {
		contextMenu->addAction(
			u"Следующий трек"_q,
			[] { Media::Player::instance()->next(kAudioType); },
			&st::menuIconSoundSelect);
	}
	contextMenu->addAction(
		u"Полный экран"_q,
		[this] {
			auto &s = GlobalState();
			s.setWallpaperEnabled(!s.wallpaperEnabled);
			syncFrameTimer();
			owner->update();
			if (controlIsland && controlIsland->isVisible()) {
				controlIsland->update();
			}
		},
		st.wallpaperEnabled
			? &st::menuIconSelect
			: &st::menuIconExpand);
	if (st.contextId) {
		contextMenu->addAction(
			u"Перейти к сообщению"_q,
			[this] {
				if (const auto item = controller->session().data().message(
						GlobalState().contextId)) {
					controller->showMessage(item);
				}
			},
			&st::menuIconShowInChat);
	}
	contextMenu->addSeparator();
	const auto adjustVolume = [this](float64 delta) {
		auto &settings = Core::App().settings();
		const auto cur = settings.songVolume();
		const auto next = std::clamp(cur + delta, 0., 1.);
		if (next > 0.) {
			settings.setRememberedSongVolume(next);
		}
		Media::Player::mixer()->setSongVolume(next);
		settings.setSongVolume(next);
		Core::App().saveSettingsDelayed();
		showVolumeIndicator(next);
	};
	contextMenu->addAction(
		u"Громкость +15%"_q,
		[adjustVolume] { adjustVolume(0.15); },
		&st::menuIconUnmute);
	contextMenu->addAction(
		u"Громкость −15%"_q,
		[adjustVolume] { adjustVolume(-0.15); },
		&st::menuIconMute);
	const auto muted = (Core::App().settings().songVolume() <= 0.001);
	contextMenu->addAction(
		muted ? u"Включить звук"_q : u"Без звука"_q,
		[this, muted] {
			auto &settings = Core::App().settings();
			const auto next = muted
				? std::clamp(settings.rememberedSongVolume(), 0.25, 1.)
				: 0.;
			Media::Player::mixer()->setSongVolume(next);
			settings.setSongVolume(next);
			Core::App().saveSettingsDelayed();
			showVolumeIndicator(next);
		},
		muted ? &st::menuIconUnmute : &st::menuIconMute);
	contextMenu->addSeparator();
	contextMenu->addAction(
		u"Закрыть плеер"_q,
		[] { Media::Player::instance()->stop(kAudioType); },
		&st::menuIconCancel);
	contextMenu->popup(globalPos);
}

void Widget::Impl::showControlIsland() {
	const auto parent = owner ? owner->parentWidget() : nullptr;
	if (!parent
		|| !GlobalState().active
		|| anchorArea.isEmpty()
		|| !owner
		|| !owner->isVisible()
		|| owner->width() < S(56)
		|| owner->height() < S(16)) {
		return;
	}
	if (!controlIsland) {
		controlIsland = base::make_unique_q<ControlIsland>(parent, this);
	}
	controlHideTimer.cancel();
	controlIsland->setRevealed(true);
}

void Widget::Impl::hideControlIsland(bool instant) {
	controlHideTimer.cancel();
	if (controlIsland) {
		controlIsland->setRevealed(false, instant);
	}
}

bool Widget::Impl::handleAppEvent(QObject *watched, QEvent *event) {
	if (!event) {
		return false;
	}
	const auto type = event->type();
	if (type == QEvent::Hide
		|| type == QEvent::Show
		|| type == QEvent::HideToParent
		|| type == QEvent::ShowToParent) {
		if (owner
			&& GlobalState().active
			&& anchorTopY > 0
			&& !anchorArea.isEmpty()
			&& watched
			&& watched->isWidgetType()) {
			const auto watchedWidget = static_cast<QWidget*>(watched);
			const auto &entries = TopBarInsets();
			const auto tracked = std::any_of(
				entries.begin(),
				entries.end(),
				[&](const TopBarInsetEntry &e) {
					const auto bar = e.bar.data();
					return bar
						&& (bar == watchedWidget
							|| watchedWidget->isAncestorOf(bar));
				});
			if (tracked) {
				updateGeometryNow();
			}
		}
		return false;
	}
	if (type != QEvent::MouseMove
		&& type != QEvent::HoverMove
		&& type != QEvent::MouseButtonPress
		&& type != QEvent::Leave
		&& type != QEvent::WindowDeactivate
		&& type != QEvent::ApplicationDeactivate) {
		return false;
	}
	if (!owner
		|| !owner->isVisible()
		|| owner->width() < S(56)
		|| owner->height() < S(16)
		|| !GlobalState().active
		|| anchorArea.isEmpty()) {
		hideControlIsland(true);
		return false;
	}
	if (type == QEvent::WindowDeactivate || type == QEvent::ApplicationDeactivate) {
		if (type == QEvent::ApplicationDeactivate || watched == owner->window()) {
			hideControlIsland(true);
		}
		return false;
	}
	const auto win = owner->window();
	if (!win || !win->isActiveWindow()) {
		hideControlIsland(true);
		return false;
	}
	if (QApplication::activePopupWidget()
		|| controller->isLayerShown()
		|| (contextMenu && contextMenu->isVisible())) {
		hideControlIsland(true);
		return false;
	}
	if (watched && watched->isWidgetType()) {
		if (static_cast<QWidget*>(watched)->window() != win) {
			return false;
		}
	}
	if (type == QEvent::Leave) {
		if (controlIsland && controlIsland->isVisible()) {
			const auto winHandle = win->windowHandle();
			const auto isWinLeave = (watched == win)
				|| (winHandle && watched == winHandle);
			const auto isChildInWin = watched
				&& watched->isWidgetType()
				&& (static_cast<QWidget*>(watched)->window() == win);
			if (isWinLeave || isChildInWin) {
				const auto globalPos = QCursor::pos();
				const auto parent = owner->parentWidget();
				const auto winPos = win->mapFromGlobal(globalPos);
				const auto parentPos = parent
					? parent->mapFromGlobal(globalPos)
					: QPoint();
				if (!win->rect().contains(winPos)
					|| !parent
					|| !isInHoverGrace(parentPos)) {
					if (!controlHideTimer.isActive()) {
						controlHideTimer.callOnce(kHoverHideDelayMs);
					}
				}
			}
		}
		return false;
	}
	const auto parent = owner->parentWidget();
	if (!parent) {
		return false;
	}
	const auto globalPos = (type == QEvent::MouseMove || type == QEvent::MouseButtonPress)
		? static_cast<QMouseEvent*>(event)->globalPosition().toPoint()
		: QCursor::pos();
	const auto localPos = parent->mapFromGlobal(globalPos);
	if (type == QEvent::MouseButtonPress) {
		if (controlIsland
			&& controlIsland->isVisible()
			&& !isInHoverGrace(localPos)) {
			hideControlIsland(false);
		}
		return false;
	}
	if (hoverTriggerRect().contains(localPos)) {
		controlHideTimer.cancel();
		showControlIsland();
	} else if (controlIsland && controlIsland->isVisible()) {
		if (isInHoverGrace(localPos)) {
			controlHideTimer.cancel();
		} else if (!controlHideTimer.isActive()) {
			controlHideTimer.callOnce(kHoverHideDelayMs);
		}
	}
	return false;
}

bool Enabled() {
	return Extera::Bool(u"maw_music_island"_q);
}

QRect ActiveRectIn(const QWidget *widget) {
	const auto island = ActiveIslandWidget().data();
	if (!widget
		|| !island
		|| !island->isVisible()
		|| island->geometry().isEmpty()
		|| island->width() < S(56)
		|| island->height() < S(16)) {
		return QRect();
	}
	const auto parent = island->parentWidget();
	if (!parent || !parent->isAncestorOf(widget)) {
		return QRect();
	}
	const auto topLevel = widget->window();
	if (!topLevel || topLevel != island->window()) {
		return QRect();
	}
	const auto mapped = QRect(
		widget->mapFrom(parent, island->pos()),
		island->size());
	if (mapped.isEmpty()) {
		return QRect();
	}
	const auto h = (widget->height() > 0) ? widget->height() : st::topBarHeight;
	if (mapped.bottom() < 0 || mapped.top() >= h) {
		return QRect();
	}
	if (widget->width() > 0
		&& (mapped.right() < 0 || mapped.left() >= widget->width())) {
		return QRect();
	}
	return mapped;
}

rpl::producer<> LayoutChanges() {
	return GlobalLayoutChanges().events();
}

void UpdateTopBarInsets(const QWidget *topBar, int leftTaken, int rightTaken) {
	if (!topBar) {
		return;
	}
	const auto clampedLeft = std::max(0, leftTaken);
	const auto clampedRight = std::max(0, rightTaken);
	auto &entries = TopBarInsets();
	entries.erase(
		std::remove_if(entries.begin(), entries.end(), [](const TopBarInsetEntry &e) {
			return !e.bar;
		}),
		entries.end());
	auto changed = false;
	auto it = std::find_if(entries.begin(), entries.end(), [&](const TopBarInsetEntry &e) {
		return e.bar.data() == topBar;
	});
	if (it != entries.end()) {
		changed = (it->leftTaken != clampedLeft)
			|| (it->rightTaken != clampedRight);
		it->leftTaken = clampedLeft;
		it->rightTaken = clampedRight;
		if (std::next(it) != entries.end()) {
			std::rotate(it, std::next(it), entries.end());
		}
	} else {
		entries.push_back(TopBarInsetEntry{
			.bar = topBar,
			.leftTaken = clampedLeft,
			.rightTaken = clampedRight,
		});
		changed = true;
	}
	const auto island = ActiveIslandWidget().data();
	if (!island || !island->_impl || !changed) {
		return;
	}
	if (TopBarMatchesAnchor(
			topBar,
			island->parentWidget(),
			island->window(),
			island->_impl->anchorArea)) {
		island->_impl->updateGeometryNow();
	}
}

void ShowOverlay(not_null<Window::SessionController*> controller) {
	if (auto island = ActiveIslandWidget()) {
		if (island->isActive()) {
			island->openExpandedPlayer();
		}
	}
}

Widget::Widget(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Ui::RpWidget(parent)
, _impl(std::make_unique<Impl>(controller, this)) {
	ActiveIslandWidget() = this;
	setAttribute(Qt::WA_TranslucentBackground, true);
	setCursor(Qt::PointingHandCursor);
	hide();

	Media::Player::instance()->updatedNotifier(
	) | rpl::on_next([=](const Media::Player::TrackState &state) {
		if (state.id.type() == kAudioType) {
			_impl->syncFromPlayer(state);
		}
	}, lifetime());

	controller->session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		auto &st = GlobalState();
		if (st.active && st.cover.isNull() && _impl->coverMedia) {
			if (const auto thumb = _impl->coverMedia->thumbnail()) {
				const auto img = thumb->original();
				if (!img.isNull()) {
					st.cover = QPixmap::fromImage(img);
					st.setAmbientCover(img);
					st.repaintTargets();
					update();
				}
			}
		}
	}, lifetime());

	Extera::Config::Instance().changes(
	) | rpl::on_next([=](const QString &key) {
		if (key == u"maw_music_island"_q) {
			_impl->syncFromPlayer(
				Media::Player::instance()->getState(kAudioType));
		} else if (key == u"maw_glass"_q
			|| key == u"md3"_q
			|| key == u"maw_base_md3"_q
			|| key == u"maw_accent_color"_q
			|| key == u"maw_glass_border"_q
			|| key == u"maw_glass_opacity"_q
			|| key == u"maw_glass_radius"_q
			|| key == u"maw_glass_unified_bg"_q) {
			update();
			if (_impl->controlIsland) {
				_impl->controlIsland->update();
			}
		}
	}, lifetime());

	_impl->syncFromPlayer(Media::Player::instance()->getState(kAudioType));
}

Widget::~Widget() = default;

bool Widget::isActive() const {
	return GlobalState().active;
}

void Widget::updateAnchor(const QRect &sectionRect, int topBarBottomY) {
	_impl->anchorArea = sectionRect;
	_impl->anchorTopY = topBarBottomY;
	_impl->updateGeometryNow();
}

rpl::producer<> Widget::layoutChanged() const {
	return _impl->layoutChanges.events();
}

void Widget::raiseWithOverlay() {
	raise();
	if (_impl->controlIsland && _impl->controlIsland->isVisible()) {
		_impl->controlIsland->raise();
	}
}

void Widget::openExpandedPlayer() {
	auto &st = GlobalState();
	if (!st.active) {
		return;
	}
	st.setWallpaperEnabled(!st.wallpaperEnabled);
	_impl->syncFrameTimer();
	update();
	if (_impl->controlIsland && _impl->controlIsland->isVisible()) {
		_impl->controlIsland->update();
	}
}

void Widget::closeExpandedPlayer() {
	GlobalState().setWallpaperEnabled(false);
	update();
	if (_impl->controlIsland && _impl->controlIsland->isVisible()) {
		_impl->controlIsland->update();
	}
}

void Widget::paintEvent(QPaintEvent *e) {
	const auto &st = GlobalState();
	const auto appear = Clamp01(
		_impl->appearAnim.value(st.active ? 1. : 0.));
	if (appear <= 0.001) {
		return;
	}

	const auto r = QRectF(rect());
	if (r.width() < S(56) || r.height() < S(16)) {
		return;
	}

	QPainter p(this);
	auto hq = PainterHighQualityEnabler(p);
	p.setOpacity(appear);

	const auto dark = Window::Theme::IsNightMode();
	const auto isMd3e = Maw::Glass::Md3ExpressiveMode();
	const auto isGlass = Maw::Glass::Enabled();
	const auto isBaseMd3 = Maw::Glass::BaseMd3Mode();

	const auto wpAlpha = st.wallpaperAlpha();
	const auto wpInk = (!st.ambientBackdrop.isNull()
		? (st.backdropIsLight ? QColor(18, 18, 22) : QColor(255, 255, 255))
		: (dark ? QColor(255, 255, 255) : QColor(18, 18, 22)));
	const auto fgPrimary = Blend(st::windowFg->c, wpInk, wpAlpha);
	const auto fgSecondary = Blend(
		st::windowSubTextFg->c,
		WithAlpha(wpInk, 165),
		wpAlpha);
	const auto accent = isMd3e
		? style::CurrentMd3Palette(dark).primary
		: ((isGlass || isBaseMd3)
			? Maw::Glass::AccentColor()
			: st::windowActiveTextFg->c);

	// 1. Mini rounded album cover (or SVG music note)
	const auto iconSz = S(22);
	const auto iconRect = QRectF(
		r.left() + S(6),
		r.center().y() - iconSz * 0.5,
		iconSz,
		iconSz);
	DrawRoundedCover(
		p,
		iconRect,
		S(6),
		st.cover,
		WithAlpha(fgPrimary, dark ? 26 : 18),
		WithAlpha(fgPrimary, 210));

	// 2. Non-truncated scrolling karaoke text (soft edge fade) or transient volume HUD
	const auto eqCenterX = r.right() - S(12);
	const auto textLeft = iconRect.right() + S(8);
	const auto textW = eqCenterX - S(10) - textLeft;
	const auto volVis = Clamp01(
		_impl->volumeOverlayAnim.value(_impl->volumeOverlayShown ? 1. : 0.));

	if (textW >= S(16)) {
		const auto textRect = QRectF(textLeft, r.top(), textW, r.height());
		if (1. - volVis > 0.01) {
			const auto dpr = devicePixelRatioF();
			const auto layerW = std::max(1, int(std::ceil(textW * dpr)));
			const auto layerH = std::max(1, int(std::ceil(r.height() * dpr)));
			QPixmap textLayer(layerW, layerH);
			textLayer.setDevicePixelRatio(dpr);
			textLayer.fill(Qt::transparent);

			bool needsEdgeFade = false;
			{
				QPainter tp(&textLayer);
				tp.setRenderHint(QPainter::Antialiasing, true);
				tp.setRenderHint(QPainter::TextAntialiasing, true);

				const auto localBox = QRectF(0., 0., textW, r.height());
				const auto fm = QFontMetricsF(_impl->compactFont);

				const auto drawScrollingLine = [&](
						const QString &txt,
						float64 prog,
						float64 yOff,
						float64 op,
						bool karaoke) {
					if (txt.isEmpty() || op <= 0.01) {
						return;
					}
					tp.save();
					tp.setOpacity(op);
					const auto fullW = fm.horizontalAdvance(txt);
					qreal scrollX = 0.;
					if (fullW > textW - S(2)) {
						needsEdgeFade = true;
						const auto overflow = fullW - (textW - S(6));
						if (karaoke) {
							const auto follow = Clamp01((prog - 0.12) / 0.76);
							const auto eased = follow * follow * (3. - 2. * follow);
							scrollX = -overflow * eased;
						} else {
							const auto cycle = 0.5 - 0.5 * std::cos(st.phaseSec * 0.55);
							scrollX = -overflow * cycle;
						}
					}
					const auto drawR = QRectF(
						scrollX,
						yOff,
						std::max(textW, fullW + S(8)),
						r.height());
					if (karaoke) {
						DrawKaraokeText(
							tp,
							drawR,
							txt,
							_impl->compactFont,
							prog,
							fgPrimary,
							WithAlpha(fgSecondary, 165),
							Qt::AlignLeft | Qt::AlignVCenter);
					} else {
						tp.setFont(_impl->compactFont);
						tp.setPen(fgPrimary);
						tp.drawText(drawR, Qt::AlignLeft | Qt::AlignVCenter, txt);
					}
					tp.restore();
				};

				if (_impl->hasSyncedLyrics() && !_impl->currLineText.isEmpty()) {
					const auto cross = Clamp01(_impl->lineCrossfadeAnim.value(1.));
					if (cross < 0.99 && !_impl->prevLineText.isEmpty()) {
						drawScrollingLine(
							_impl->prevLineText,
							1.,
							-S(7) * cross,
							1. - cross,
							true);
					}
					drawScrollingLine(
						_impl->currLineText,
						_impl->smoothProg,
						S(7) * (1. - cross),
						cross,
						true);
				} else if (_impl->hasSyncedLyrics() && st.isInstrumentalNow()) {
					DrawPulsingDots(
						tp,
						QPointF(S(18), localBox.center().y()),
						S(2.4),
						S(8),
						st.phaseSec,
						WithAlpha(fgPrimary, 200));
				} else {
					drawScrollingLine(st.title, 1., 0., 1., false);
				}

				if (needsEdgeFade && textW > S(24)) {
					tp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
					QLinearGradient mask(0., 0., textW, 0.);
					const auto fadeFrac = std::min(0.10, S(12) / textW);
					mask.setColorAt(0., QColor(0, 0, 0, 0));
					mask.setColorAt(fadeFrac, QColor(0, 0, 0, 255));
					mask.setColorAt(1. - fadeFrac, QColor(0, 0, 0, 255));
					mask.setColorAt(1., QColor(0, 0, 0, 0));
					tp.fillRect(localBox, mask);
				}
			}
			p.save();
			p.setOpacity(appear * (1. - volVis));
			p.drawPixmap(textRect.topLeft(), textLayer);
			p.restore();
		}
		if (volVis > 0.01) {
			p.save();
			p.setOpacity(appear * volVis);
			p.setFont(_impl->compactFont);
			const auto vol = Clamp01(_impl->displayedVolume);
			const auto pct = int(std::round(vol * 100.));
			const auto label = QString::number(pct) + u"%"_q;
			const auto fm = QFontMetricsF(_impl->compactFont);
			const auto labelW = fm.horizontalAdvance(u"100%"_q);
			if (textW >= labelW + S(32)) {
				const auto barW = std::min<qreal>(
					S(72),
					textW - labelW - S(8));
				const auto barH = qreal(S(4));
				const auto totalW = barW + S(8) + fm.horizontalAdvance(label);
				const auto startX = textRect.left()
					+ std::max<qreal>(0., (textW - totalW) * 0.5);
				const auto barRect = QRectF(
					startX,
					textRect.center().y() - barH * 0.5,
					barW,
					barH);
				p.setPen(Qt::NoPen);
				p.setBrush(WithAlpha(fgPrimary, dark ? 44 : 30));
				p.drawRoundedRect(barRect, barH * 0.5, barH * 0.5);
				const auto fillW = barW * vol;
				if (fillW > 0.5) {
					p.setBrush(accent);
					p.drawRoundedRect(
						QRectF(barRect.left(), barRect.top(), fillW, barH),
						barH * 0.5,
						barH * 0.5);
				}
				p.setPen(fgPrimary);
				p.drawText(
					QRectF(
						barRect.right() + S(8),
						textRect.top(),
						textRect.right() - (barRect.right() + S(8)),
						textRect.height()),
					Qt::AlignLeft | Qt::AlignVCenter,
					label);
			} else {
				p.setPen(fgPrimary);
				p.drawText(textRect, Qt::AlignCenter, label);
			}
			p.restore();
		}
	}

	// 3. Mini equalizer (accented when Lyrics Wallpaper mode is active)
	DrawMiniEqualizer(
		p,
		QPointF(eqCenterX, r.center().y()),
		S(11),
		st.phaseSec,
		st.playing,
		st.wallpaperEnabled ? accent : WithAlpha(fgPrimary, 190));
}

void Widget::mousePressEvent(QMouseEvent *e) {
	if (width() < S(56) || height() < S(16) || !GlobalState().active) {
		_impl->leftPressed = false;
		Ui::RpWidget::mousePressEvent(e);
		return;
	}
	if (e->button() == Qt::LeftButton) {
		_impl->leftPressed = true;
		e->accept();
		return;
	}
	Ui::RpWidget::mousePressEvent(e);
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	Ui::RpWidget::mouseMoveEvent(e);
}

void Widget::mouseReleaseEvent(QMouseEvent *e) {
	if (width() < S(56) || height() < S(16)) {
		_impl->leftPressed = false;
		Ui::RpWidget::mouseReleaseEvent(e);
		return;
	}
	if (e->button() == Qt::LeftButton) {
		const auto wasPressed = base::take(_impl->leftPressed);
		if (wasPressed && rect().contains(e->pos()) && GlobalState().active) {
			Media::Player::instance()->playPause(kAudioType);
		}
		e->accept();
		return;
	}
	Ui::RpWidget::mouseReleaseEvent(e);
}

void Widget::wheelEvent(QWheelEvent *e) {
	if (!GlobalState().active || width() < S(56) || height() < S(16)) {
		Ui::RpWidget::wheelEvent(e);
		return;
	}
	auto stepRatio = 0.;
	const auto angleY = e->angleDelta().y();
	if (angleY != 0) {
		stepRatio = float64(angleY) / float64(QWheelEvent::DefaultDeltasPerStep);
	} else if (!e->pixelDelta().isNull() && e->pixelDelta().y() != 0) {
		stepRatio = float64(e->pixelDelta().y()) / 40.;
	}
	if (stepRatio != 0.) {
		auto &settings = Core::App().settings();
		const auto current = settings.songVolume();
		const auto next = std::clamp(
			current + stepRatio * kVolumeWheelStep,
			0.,
			1.);
		if (next > 0.) {
			settings.setRememberedSongVolume(next);
		}
		if (next != current) {
			Media::Player::mixer()->setSongVolume(next);
			settings.setSongVolume(next);
		}
		Core::App().saveSettingsDelayed();
		_impl->showVolumeIndicator(next);
	}
	e->accept();
}

void Widget::showEvent(QShowEvent *e) {
	if (!GlobalState().active
		|| width() < S(56)
		|| height() < S(16)
		|| _impl->anchorArea.isEmpty()) {
		hide();
		return;
	}
	Ui::RpWidget::showEvent(e);
	GlobalLayoutChanges().fire({});
}

void Widget::hideEvent(QHideEvent *e) {
	_impl->leftPressed = false;
	_impl->hideControlIsland(true);
	Ui::RpWidget::hideEvent(e);
	GlobalLayoutChanges().fire({});
}

void Widget::leaveEventHook(QEvent *e) {
	Ui::RpWidget::leaveEventHook(e);
}

void Widget::contextMenuEvent(QContextMenuEvent *e) {
	if (!GlobalState().active || width() < S(56) || height() < S(16)) {
		return;
	}
	_impl->showContextMenu(e->globalPos());
	e->accept();
}

} // namespace Maw::MusicIsland
