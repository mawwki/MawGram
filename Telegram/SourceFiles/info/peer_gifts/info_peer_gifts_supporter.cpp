#include "info/peer_gifts/info_peer_gifts_supporter.h"

#include "crl/crl_time.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QMargins>
#include <QtCore/QPointer>
#include <QtGui/QFontMetricsF>
#include <QtGui/QGuiApplication>
#include <QtGui/QHideEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QTransform>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QRadialGradient>
#include <QtGui/QShowEvent>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Info::PeerGifts {
namespace {

constexpr auto kCardHeight = 118;
constexpr auto kModalMedallionSize = 188;
constexpr auto kShimmerInterval = 40;
constexpr auto kShimmerPeriod = crl::time(4200);

[[nodiscard]] QString TierKey(const QString &artKey) {
	return (artKey == u"gold"_q || artKey == u"diamond"_q)
		? artKey
		: u"silver"_q;
}

[[nodiscard]] QString TierName(const QString &tier) {
	if (tier == u"gold"_q) {
		return u"Золотой Комару"_q;
	} else if (tier == u"diamond"_q) {
		return u"Алмазный Комару"_q;
	}
	return u"Серебряный Комару"_q;
}

[[nodiscard]] QLinearGradient CardGradient(
		const QRectF &r,
		const QString &tier) {
	auto gradient = QLinearGradient(r.topLeft(), r.bottomRight());
	if (tier == u"gold"_q) {
		gradient.setColorAt(0., QColor(64, 30, 104));
		gradient.setColorAt(0.52, QColor(148, 60, 62));
		gradient.setColorAt(1., QColor(198, 121, 42));
	} else if (tier == u"diamond"_q) {
		gradient.setColorAt(0., QColor(32, 28, 94));
		gradient.setColorAt(0.52, QColor(18, 96, 132));
		gradient.setColorAt(1., QColor(42, 168, 178));
	} else {
		gradient.setColorAt(0., QColor(35, 41, 62));
		gradient.setColorAt(0.52, QColor(72, 86, 116));
		gradient.setColorAt(1., QColor(126, 142, 172));
	}
	return gradient;
}

void PaintKomaru(QPainter &p, const QRectF &box, const QString &tier) {
	const auto scale = std::clamp(box.height() / 62., 0.4, 8.);
	p.save();
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(255, 255, 255, 30));
	p.setPen(QPen(QColor(255, 255, 255, 48), 1. * scale));
	p.drawRoundedRect(box, 19. * scale, 19. * scale);
	p.setPen(Qt::NoPen);
	p.translate(box.center().x() - 31. * scale, box.top());
	p.scale(scale, scale);

	const auto cx = 31.;
	const auto top = 0.;
	QColor fur(215, 222, 232);
	QColor furLight(246, 249, 255);
	QColor accent(112, 126, 150);
	QColor innerEar(201, 174, 190);
	if (tier == u"gold"_q) {
		fur = QColor(244, 185, 64);
		furLight = QColor(255, 233, 158);
		accent = QColor(126, 78, 18);
		innerEar = QColor(255, 208, 180);
	} else if (tier == u"diamond"_q) {
		fur = QColor(122, 226, 242);
		furLight = QColor(215, 252, 255);
		accent = QColor(30, 88, 130);
		innerEar = QColor(186, 174, 244);
	}

	// Cat ears.
	auto leftEar = QPainterPath();
	leftEar.moveTo(cx - 21., top + 26.);
	leftEar.lineTo(cx - 19., top + 6.);
	leftEar.quadTo(cx - 18., top + 3., cx - 15., top + 6.);
	leftEar.lineTo(cx - 4., top + 17.);
	leftEar.closeSubpath();
	auto rightEar = QPainterPath(leftEar);
	auto flip = QTransform();
	flip.translate(2. * cx, 0.);
	flip.scale(-1., 1.);
	rightEar = flip.map(leftEar);
	p.setBrush(fur);
	p.drawPath(leftEar);
	p.drawPath(rightEar);
	p.setBrush(innerEar);
	auto inner = QPainterPath();
	inner.moveTo(cx - 17., top + 21.);
	inner.lineTo(cx - 16., top + 11.);
	inner.lineTo(cx - 8., top + 18.);
	inner.closeSubpath();
	p.drawPath(inner);
	auto innerRight = flip.map(inner);
	p.drawPath(innerRight);

	// Komaru's round cat face.
	p.setBrush(furLight);
	p.drawEllipse(QRectF(cx - 23., top + 17., 46., 38.));
	// Soft cheek spots.
	p.setBrush(QColor(255, 255, 255, 120));
	p.drawEllipse(QPointF(cx, top + 47.), 10., 6.);
	p.setBrush(fur);
	p.drawEllipse(QPointF(cx - 17., top + 28.), 5., 5.);
	p.drawEllipse(QPointF(cx + 17., top + 28.), 5., 5.);

	// Eyes and highlights.
	p.setBrush(accent);
	p.drawEllipse(QPointF(cx - 8.5, top + 33.5), 2.5, 3.4);
	p.drawEllipse(QPointF(cx + 8.5, top + 33.5), 2.5, 3.4);
	p.setBrush(Qt::white);
	p.drawEllipse(QPointF(cx - 9.3, top + 32.4), .85, .85);
	p.drawEllipse(QPointF(cx + 7.7, top + 32.4), .85, .85);
	// Tiny nose and mouth.
	auto nose = QPainterPath();
	nose.moveTo(cx - 2.2, top + 38.4);
	nose.lineTo(cx + 2.2, top + 38.4);
	nose.lineTo(cx, top + 40.7);
	nose.closeSubpath();
	p.setBrush(innerEar);
	p.drawPath(nose);
	auto mouthPen = QPen(accent, 1.15);
	mouthPen.setCapStyle(Qt::RoundCap);
	p.setPen(mouthPen);
	p.setBrush(Qt::NoBrush);
	p.drawArc(QRectF(cx - 4.8, top + 40., 4.8, 4.6), 180 * 16, 180 * 16);
	p.drawArc(QRectF(cx, top + 40., 4.8, 4.6), 180 * 16, 180 * 16);
	// Whiskers.
	auto whisker = QPen(accent, 1.0);
	whisker.setCapStyle(Qt::RoundCap);
	p.setPen(whisker);
	for (const auto sign : { -1., 1. }) {
		p.drawLine(QPointF(cx + sign * 14., top + 40.), QPointF(cx + sign * 23., top + 38.5));
		p.drawLine(QPointF(cx + sign * 14., top + 43.), QPointF(cx + sign * 23., top + 44.5));
	}
	p.restore();
}

[[nodiscard]] QColor TierAccent(const QString &tier) {
	if (tier == u"gold"_q) {
		return QColor(255, 214, 110);
	} else if (tier == u"diamond"_q) {
		return QColor(128, 228, 255);
	}
	return QColor(208, 220, 242);
}

[[nodiscard]] QColor TierGlow(const QString &tier) {
	if (tier == u"gold"_q) {
		return QColor(246, 178, 56);
	} else if (tier == u"diamond"_q) {
		return QColor(56, 198, 244);
	}
	return QColor(152, 172, 210);
}

[[nodiscard]] QPainterPath SparklePath(const QPointF &c, double r) {
	const auto inner = r * 0.24;
	QPainterPath path;
	path.moveTo(c.x(), c.y() - r);
	path.quadTo(c.x() + inner * 0.35, c.y() - inner * 0.35, c.x() + r, c.y());
	path.quadTo(c.x() + inner * 0.35, c.y() + inner * 0.35, c.x(), c.y() + r);
	path.quadTo(c.x() - inner * 0.35, c.y() + inner * 0.35, c.x() - r, c.y());
	path.quadTo(c.x() - inner * 0.35, c.y() - inner * 0.35, c.x(), c.y() - r);
	path.closeSubpath();
	return path;
}

class SupporterGiftArtwork final : public Ui::RpWidget {
public:
	SupporterGiftArtwork(QWidget *parent, const QString &tier, int number)
	: Ui::RpWidget(parent)
	, _tier(tier)
	, _number(number) {
		setMinimumWidth(260);
		setFixedHeight(262);
		setMouseTracking(true);
		Extera::SupporterGifts::EnsureArtwork(_tier);
		Extera::SupporterGifts::Changes(
		) | rpl::on_next([this] {
			update();
		}, lifetime());
		_animTimer.setInterval(16);
		QObject::connect(&_animTimer, &QTimer::timeout, this, [this] {
			_tiltX += (_targetX - _tiltX) * 0.14;
			_tiltY += (_targetY - _tiltY) * 0.14;
			_phase += 0.022;
			update();
		});
		_animTimer.start();
	}

protected:
	void mouseMoveEvent(QMouseEvent *e) override {
		const auto c = QPointF(rect().center());
		const auto nx = std::clamp((e->position().x() - c.x()) / (width() * 0.5), -1., 1.);
		const auto ny = std::clamp((e->position().y() - c.y()) / (height() * 0.5), -1., 1.);
		_targetY = nx * 16.0;
		_targetX = -ny * 16.0;
		Ui::RpWidget::mouseMoveEvent(e);
	}

	void leaveEventHook(QEvent *e) override {
		_targetX = 0.;
		_targetY = 0.;
		Ui::RpWidget::leaveEventHook(e);
	}

	void paintEvent(QPaintEvent *e) override {
		(void)e;
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);

		const auto full = QRectF(rect());
		const auto accent = TierAccent(_tier);
		const auto glowColor = TierGlow(_tier);
		constexpr auto kMedal = 166.0;
		const auto center = QPointF(full.center().x(), 106.0);
		const auto r = QRectF(
			center.x() - kMedal * 0.5,
			center.y() - kMedal * 0.5,
			kMedal,
			kMedal);

		// Wide, soft atmospheric glow safely contained within widget bounds
		auto outerGlow = QRadialGradient(
			center + QPointF(_tiltY * 0.45, -_tiltX * 0.45),
			116.0);
		auto g0 = glowColor;
		g0.setAlpha(68 + int(14.0 * std::sin(_phase * 1.4)));
		auto g1 = glowColor;
		g1.setAlpha(20);
		auto g2 = glowColor;
		g2.setAlpha(0);
		outerGlow.setColorAt(0.0, g0);
		outerGlow.setColorAt(0.55, g1);
		outerGlow.setColorAt(1.0, g2);
		p.fillRect(full, outerGlow);

		// Delicate 4-point sparkles cleanly inside the widget bounds
		struct SparkleSpec { double angle; double dist; double size; double speed; double offset; };
		constexpr SparkleSpec kSparkles[] = {
			{ -0.52, 99.0, 8.0, 1.3, 0.2 },
			{  0.48, 102.0, 6.0, 1.7, 1.4 },
			{  2.62, 100.0, 7.5, 1.1, 2.7 },
			{ -2.48, 98.0, 6.5, 1.9, 3.8 },
		};
		for (const auto &s : kSparkles) {
			const auto drift = 3.0 * std::sin(_phase * s.speed + s.offset);
			const auto px = std::clamp(
				center.x() + std::cos(s.angle) * (s.dist + drift) - _tiltY * 0.65,
				16.0, full.width() - 16.0);
			const auto py = std::clamp(
				center.y() + std::sin(s.angle) * (s.dist + drift) + _tiltX * 0.65,
				16.0, 198.0);
			const auto twinkle = 0.45 + 0.55 * std::sin(_phase * s.speed * 1.5 + s.offset);
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(255, 255, 255, int(100 + 135 * twinkle)));
			p.drawPath(SparklePath(QPointF(px, py), s.size * (0.7 + 0.3 * twinkle)));
		}

		// Smooth 3D perspective tilt transform
		QTransform tf;
		tf.translate(center.x(), center.y());
		tf.rotate(_tiltX, Qt::XAxis);
		tf.rotate(_tiltY, Qt::YAxis);
		tf.translate(-center.x(), -center.y());
		p.save();
		p.setTransform(tf, true);

		// Subtle metallic ring
		const auto outerCircle = r.adjusted(1., 1., -1., -1.);
		auto ringGrad = QLinearGradient(outerCircle.topLeft(), outerCircle.bottomRight());
		ringGrad.setColorAt(0.0, accent.lighter(124));
		ringGrad.setColorAt(0.45, accent);
		ringGrad.setColorAt(1.0, glowColor.darker(135));
		p.setPen(Qt::NoPen);
		p.setBrush(ringGrad);
		p.drawEllipse(outerCircle);

		// Soft luminous interior backdrop so the Komaru sprite feels naturally integrated
		const auto innerCircle = r.adjusted(5.5, 5.5, -5.5, -5.5);
		QPainterPath clip;
		clip.addEllipse(innerCircle);
		auto innerBg = QRadialGradient(
			innerCircle.center() - QPointF(0.0, innerCircle.height() * 0.08),
			innerCircle.width() * 0.56);
		if (_tier == u"gold"_q) {
			innerBg.setColorAt(0.0, QColor(172, 122, 42));
			innerBg.setColorAt(0.65, QColor(98, 62, 18));
			innerBg.setColorAt(1.0, QColor(48, 28, 10));
		} else if (_tier == u"diamond"_q) {
			innerBg.setColorAt(0.0, QColor(88, 178, 224));
			innerBg.setColorAt(0.65, QColor(34, 92, 146));
			innerBg.setColorAt(1.0, QColor(16, 42, 78));
		} else {
			innerBg.setColorAt(0.0, QColor(142, 156, 182));
			innerBg.setColorAt(0.65, QColor(78, 88, 112));
			innerBg.setColorAt(1.0, QColor(38, 44, 62));
		}
		p.fillPath(clip, innerBg);

		p.save();
		p.setClipPath(clip);
		const auto artwork = Extera::SupporterGifts::Artwork(_tier);
		if (!artwork.isNull()) {
			const auto artRect = innerCircle.adjusted(2., 2., -2., -2.);
			p.drawImage(artRect, artwork, QRectF(artwork.rect()));
		}

		// Gentle periodic sheen sweeping across the medallion
		const auto sweep = std::fmod(_phase * 0.20, 2.4) - 0.7;
		const auto sheenX = innerCircle.left() + innerCircle.width() * sweep;
		auto sheen = QLinearGradient(
			sheenX - 42.0, innerCircle.top(),
			sheenX + 42.0, innerCircle.bottom());
		sheen.setColorAt(0.0, QColor(255, 255, 255, 0));
		sheen.setColorAt(0.5, QColor(255, 255, 255, 48));
		sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
		p.fillRect(innerCircle, sheen);

		// Cursor-following specular glare
		const auto glareCenter = QPointF(
			center.x() + _tiltY * 3.2,
			center.y() - _tiltX * 3.2 - 14.0);
		auto glare = QRadialGradient(glareCenter, innerCircle.width() * 0.56);
		glare.setColorAt(0.0, QColor(255, 255, 255, 52));
		glare.setColorAt(1.0, QColor(255, 255, 255, 0));
		p.fillRect(innerCircle, glare);
		p.restore();

		p.setPen(QPen(QColor(255, 255, 255, 86), 1.0));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(innerCircle.adjusted(0.5, 0.5, -0.5, -0.5));
		p.restore();

		// Clean centered tier title + #0001 badge directly underneath
		auto titleFont = p.font();
		titleFont.setFamily(u"Segoe UI"_q);
		titleFont.setPixelSize(19);
		titleFont.setWeight(QFont::DemiBold);
		p.setFont(titleFont);
		p.setPen(Qt::white);
		p.drawText(
			QRectF(12.0, 202.0, full.width() - 24.0, 26.0),
			Qt::AlignCenter,
			TierName(_tier));

		if (_number > 0) {
			auto subFont = p.font();
			subFont.setFamily(u"Segoe UI"_q);
			subFont.setPixelSize(12);
			subFont.setWeight(QFont::DemiBold);
			p.setFont(subFont);
			const auto numStr = u"Коллекционный подарок · #"_q
				+ QString::number(_number).rightJustified(4, u'0');
			auto subColor = accent;
			subColor.setAlpha(218);
			p.setPen(subColor);
			p.drawText(
				QRectF(12.0, 230.0, full.width() - 24.0, 20.0),
				Qt::AlignCenter,
				numStr);
		}
	}

private:
	QString _tier;
	int _number = 0;
	QTimer _animTimer;
	double _tiltX = 0.;
	double _tiltY = 0.;
	double _targetX = 0.;
	double _targetY = 0.;
	double _phase = 0.;
};

class SupporterGiftMetaCard final : public Ui::RpWidget {
public:
	struct Row {
		QString label;
		QString value;
	};

	SupporterGiftMetaCard(QWidget *parent, std::vector<Row> rows)
	: Ui::RpWidget(parent)
	, _rows(std::move(rows)) {
		constexpr auto kRowH = 34;
		setFixedHeight(int(_rows.size()) * kRowH + 16);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		(void)e;
		auto p = QPainter(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(255, 255, 255, 16));
		p.drawRoundedRect(r, 16.0, 16.0);

		auto labelFont = p.font();
		labelFont.setFamily(u"Segoe UI"_q);
		labelFont.setPixelSize(13);
		labelFont.setWeight(QFont::Normal);

		auto valueFont = labelFont;
		valueFont.setWeight(QFont::DemiBold);

		constexpr auto kRowH = 34.0;
		for (size_t i = 0; i < _rows.size(); ++i) {
			const auto y = 8.0 + i * kRowH;
			if (i > 0) {
				p.setPen(QPen(QColor(255, 255, 255, 14), 1.0));
				p.drawLine(QPointF(r.left() + 16.0, y), QPointF(r.right() - 16.0, y));
			}
			const auto rowRect = QRectF(r.left() + 16.0, y, r.width() - 32.0, kRowH);
			p.setFont(labelFont);
			p.setPen(QColor(255, 255, 255, 148));
			p.drawText(rowRect, Qt::AlignLeft | Qt::AlignVCenter, _rows[i].label);

			p.setFont(valueFont);
			p.setPen(QColor(255, 255, 255, 238));
			const auto maxValW = rowRect.width() * 0.62;
			const auto elided = QFontMetricsF(valueFont).elidedText(
				_rows[i].value,
				Qt::ElideRight,
				maxValW);
			p.drawText(rowRect, Qt::AlignRight | Qt::AlignVCenter, elided);
		}
	}

private:
	std::vector<Row> _rows;
};

[[nodiscard]] bool HasVisibleText(const QString &s) {
	for (const auto &ch : s) {
		if (ch.isLetterOrNumber()) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] QString IssuerLabel(not_null<PeerData*> peer, uint64 issuerId) {
	if (!issuerId) {
		return u"Команда MawGram"_q;
	}
	if (const auto issuer = peer->owner().peerLoaded(PeerId(issuerId))) {
		const auto name = issuer->name().trimmed();
		if (HasVisibleText(name)) {
			return name;
		}
		const auto username = issuer->username().trimmed();
		if (HasVisibleText(username)) {
			return u"@"_q + username;
		}
	}
	return u"ID "_q + QString::number(issuerId);
}

[[nodiscard]] QString PeerLabel(not_null<PeerData*> peer) {
	const auto name = peer->name().trimmed();
	if (HasVisibleText(name)) {
		return name;
	}
	const auto username = peer->username().trimmed();
	if (HasVisibleText(username)) {
		return u"@"_q + username;
	}
	return u"ID "_q + QString::number(peer->id.value);
}

} // namespace

SupporterGiftCard::SupporterGiftCard(QWidget *parent)
: Ui::AbstractButton(parent) {
	setFixedHeight(kCardHeight);
	_shimmerTimer.setInterval(kShimmerInterval);
	QObject::connect(&_shimmerTimer, &QTimer::timeout, this, [this] {
		if (!_gift) {
			_shimmerTimer.stop();
			return;
		}
		if (QGuiApplication::applicationState() == Qt::ApplicationActive) {
			update();
		}
	});
}

void SupporterGiftCard::setGift(const Extera::SupporterGifts::Gift &gift) {
	_gift = gift;
	if (_gift) {
		Extera::SupporterGifts::EnsureArtwork(TierKey(_gift.artKey));
		if (isVisible() && !_shimmerTimer.isActive()) {
			_shimmerStarted = crl::now();
			_shimmerTimer.start();
		}
	} else {
		_shimmerTimer.stop();
		_shimmerStarted = 0;
	}
	update();
}

void SupporterGiftCard::showEvent(QShowEvent *e) {
	Ui::AbstractButton::showEvent(e);
	if (_gift) {
		if (!_shimmerStarted) {
			_shimmerStarted = crl::now();
		}
		if (!_shimmerTimer.isActive()) {
			_shimmerTimer.start();
		}
	}
}

void SupporterGiftCard::hideEvent(QHideEvent *e) {
	_shimmerTimer.stop();
	_shimmerStarted = 0;
	Ui::AbstractButton::hideEvent(e);
}

void SupporterGiftCard::paintEvent(QPaintEvent *e) {
	(void)e;
	if (!_gift) {
		return;
	}
	auto p = QPainter(this);
	p.setRenderHint(QPainter::Antialiasing, true);
	const auto r = QRectF(rect()).adjusted(1., 1., -1., -1.);
	if (r.width() < 150. || r.height() < 60.) {
		return;
	}
	auto shape = QPainterPath();
	shape.addRoundedRect(r, 22., 22.);

	const auto tier = TierKey(_gift.artKey);
	const auto elapsed = _shimmerStarted
		? std::max<crl::time>(crl::now() - _shimmerStarted, 0)
		: crl::time(0);
	const auto phase = double(elapsed % kShimmerPeriod)
		/ double(kShimmerPeriod);

	p.fillPath(shape, CardGradient(r, tier));

	const auto icon = QRectF(r.left() + 17., r.center().y() - 31., 62., 62.);
	const auto textLeft = icon.right() + 15.;
	const auto pillWidth = 68.;
	const auto textRight = r.right() - 18. - pillWidth - 10.;

	p.save();
	p.setClipPath(shape);
	auto halo = QRadialGradient(
		QPointF(r.left() + r.width() * 0.72, r.top() + r.height() * 0.1),
		r.width() * 0.7);
	halo.setColorAt(0., QColor(255, 255, 255, 46));
	halo.setColorAt(1., QColor(255, 255, 255, 0));
	p.fillRect(r, halo);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(255, 255, 255, 30));
	p.drawEllipse(QPointF(r.right() - 54., r.top() + 22.), 56., 56.);
	p.setBrush(QColor(255, 255, 255, 22));
	p.drawEllipse(QPointF(r.right() - 6., r.bottom() + 2.), 78., 78.);

	// Keep the text side dark enough for white labels on every tier, in
	// both light and dark themes and independent of the accent color.
	auto scrim = QLinearGradient(textLeft - 18., 0., r.right(), 0.);
	scrim.setColorAt(0., QColor(7, 9, 20, 0));
	scrim.setColorAt(0.28, QColor(7, 9, 20, 118));
	scrim.setColorAt(0.7, QColor(7, 9, 20, 156));
	scrim.setColorAt(1., QColor(7, 9, 20, 168));
	p.fillRect(
		QRectF(textLeft - 18., r.top(), r.right() - textLeft + 18., r.height()),
		scrim);

	// Slow iridescent glint under the text, clipped to the card.
	const auto band = std::max(110., r.width() * 0.46);
	const auto fromX = r.left() - band + (r.width() + 2. * band) * phase;
	auto glint = QLinearGradient(fromX, r.top(), fromX + band, r.bottom());
	glint.setColorAt(0., QColor(255, 255, 255, 0));
	glint.setColorAt(0.28, QColor(255, 207, 140, 22));
	glint.setColorAt(0.5, QColor(255, 255, 255, 58));
	glint.setColorAt(0.72, QColor(150, 224, 255, 24));
	glint.setColorAt(1., QColor(255, 255, 255, 0));
	p.fillRect(r, glint);

	auto starIndex = 0;
	for (const auto &star : {
			std::pair<float, float>{0.52f, 0.19f},
			std::pair<float, float>{0.61f, 0.76f},
			std::pair<float, float>{0.84f, 0.31f} }) {
		const auto twinkle = 0.55
			+ 0.45 * std::sin(phase * 6.2831853 + starIndex * 2.1);
		p.setBrush(QColor(255, 255, 255, int(55 + 80 * twinkle)));
		p.drawEllipse(
			QPointF(
				r.left() + r.width() * star.first,
				r.top() + r.height() * star.second),
			1.8,
			1.8);
		++starIndex;
	}
	if (isOver() || isDown()) {
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(255, 255, 255, isDown() ? 22 : 14));
		p.drawPath(shape);
	}
	p.restore();

	p.setPen(QPen(QColor(255, 255, 255, isOver() ? 96 : 58), 1.2));
	p.setBrush(Qt::NoBrush);
	p.drawPath(shape);

	const auto artwork = Extera::SupporterGifts::Artwork(tier);
	if (artwork.isNull()) {
		// The vector is shown only while the server-hosted PNG is loading.
		PaintKomaru(p, icon, tier);
	} else {
		p.setPen(QPen(QColor(255, 255, 255, 48), 1.));
		p.setBrush(QColor(255, 255, 255, 30));
		p.drawRoundedRect(icon, 19., 19.);
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.drawImage(icon.adjusted(3., 3., -3., -3.), artwork);
	}

	auto font = p.font();
	font.setFamily(u"Segoe UI"_q);
	font.setPixelSize(11);
	font.setWeight(QFont::DemiBold);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 1.15);
	p.setFont(font);
	p.setPen(QColor(255, 255, 255, 232));
	const auto capsWidth = std::max(10., textRight - textLeft);
	const auto caps = QFontMetricsF(font).elidedText(
		u"MAWGRAM SUPPORTER GIFT"_q,
		Qt::ElideRight,
		capsWidth);
	p.drawText(
		QRectF(textLeft, r.top() + 12., capsWidth, 17.),
		Qt::AlignLeft | Qt::AlignVCenter,
		caps);

	font = p.font();
	font.setPixelSize(21);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 0.);
	font.setWeight(QFont::DemiBold);
	p.setFont(font);
	const auto titleWidth = std::max(10., textRight - textLeft);
	const auto title = QFontMetricsF(font).elidedText(
		u"MawGram Supporter Gift"_q,
		Qt::ElideRight,
		titleWidth);
	const auto titleRect = QRectF(
		textLeft,
		r.top() + 33.,
		titleWidth,
		32.);
	p.setPen(QColor(0, 0, 0, 96));
	p.drawText(
		titleRect.translated(0., 1.),
		Qt::AlignLeft | Qt::AlignVCenter,
		title);
	p.setPen(Qt::white);
	p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, title);

	font = p.font();
	font.setPixelSize(13);
	font.setWeight(QFont::Normal);
	p.setFont(font);
	p.setPen(QColor(255, 255, 255, 236));
	auto note = _gift.message.isEmpty()
		? u"Котик Комару • подарок от команды MawGram"_q
		: _gift.message;
	note.replace(u'\n', u' ').replace(u'\r', u' ');
	const auto noteWidth = std::max(10., r.right() - 18. - textLeft);
	const auto elidedNote = QFontMetricsF(font).elidedText(
		note,
		Qt::ElideRight,
		noteWidth);
	p.drawText(
		QRectF(textLeft, r.top() + 71., noteWidth, 22.),
		Qt::AlignLeft | Qt::AlignVCenter,
		elidedNote);

	const auto pill = QRectF(
		r.right() - 18. - pillWidth,
		r.top() + 26.,
		pillWidth,
		33.);
	p.setPen(QPen(QColor(255, 235, 190, 204), 1.2));
	p.setBrush(QColor(8, 10, 22, 168));
	p.drawRoundedRect(pill, 16.5, 16.5);
	font = p.font();
	font.setPixelSize(16);
	font.setWeight(QFont::DemiBold);
	p.setFont(font);
	p.setPen(QColor(255, 248, 224));
	p.drawText(
		pill,
		Qt::AlignCenter,
		u"#"_q + QString::number(_gift.number).rightJustified(4, u'0'));

	font = p.font();
	font.setPixelSize(10);
	font.setWeight(QFont::DemiBold);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 1.0);
	p.setFont(font);
	p.setPen(QColor(255, 255, 255, 222));
	p.drawText(
		QRectF(pill.left(), r.top() + 70., pill.width(), 16.),
		Qt::AlignCenter,
		tier.toUpper());
}

void ShowSupporterGiftBox(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		const Extera::SupporterGifts::Gift &gift) {
	const auto tier = TierKey(gift.artKey);
	const auto issuer = IssuerLabel(peer, gift.issuerId);
	const auto recipient = PeerLabel(peer);
	const auto message = gift.message.trimmed().isEmpty()
		? u"Спасибо за поддержку MawGram!"_q
		: gift.message.trimmed();
	auto rows = std::vector<SupporterGiftMetaCard::Row>();
	rows.push_back({ u"Отправитель"_q, issuer });
	rows.push_back({ u"Получатель"_q, recipient });
	if (gift.issuedAt > 0) {
		rows.push_back({
			u"Дата выдачи"_q,
			QDateTime::fromSecsSinceEpoch(gift.issuedAt).toString(
				u"dd.MM.yyyy · HH:mm"_q),
		});
	}
	if (gift.number > 0) {
		rows.push_back({
			u"Серийный номер"_q,
			u"#"_q + QString::number(gift.number).rightJustified(4, u'0'),
		});
	}

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(st::boxWideWidth);
		box->setTitle(rpl::single(u"Подарок MawGram"_q));
		box->addRow(
			object_ptr<SupporterGiftArtwork>(box, tier, gift.number),
			QMargins(0, 2, 0, 8));
		const auto text = box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				rpl::single(message),
				st::boxLabel),
			QMargins(28, 0, 28, 14),
			style::al_center);
		text->setSelectable(true);
		box->addRow(
			object_ptr<SupporterGiftMetaCard>(box, rows),
			QMargins(20, 0, 20, 12));
		box->addButton(rpl::single(u"Готово"_q), [=] {
			box->closeBox();
		});
	}));
}

void ShowSupporterModerationDialog(
	QWidget *parent,
	uint64 issuerId,
	uint64 targetUserId) {
	auto dialog = QDialog(parent);
	dialog.setWindowTitle(u"Модерация MawGram"_q);
	dialog.setMinimumWidth(420);
	auto layout = new QVBoxLayout(&dialog);
	layout->setSpacing(10);
	layout->addWidget(new QLabel(u"Telegram ID пользователя:"_q, &dialog));
	auto target = new QLineEdit(QString::number(targetUserId), &dialog);
	target->setPlaceholderText(u"Например, 123456789"_q);
	layout->addWidget(target);
	layout->addWidget(new QLabel(u"Действие:"_q, &dialog));
	auto action = new QComboBox(&dialog);
	action->addItem(u"Забанить в клиенте MawGram"_q, true);
	action->addItem(u"Разбанить в клиенте MawGram"_q, false);
	layout->addWidget(action);
	layout->addWidget(new QLabel(u"Причина (необязательно):"_q, &dialog));
	auto reason = new QLineEdit(&dialog);
	reason->setMaxLength(200);
	reason->setPlaceholderText(u"Например: нарушение правил"_q);
	layout->addWidget(reason);
	layout->addWidget(new QLabel(
		u"Это бан только в клиенте MawGram, не блокировка Telegram."_q,
		&dialog));
	auto buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		&dialog);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);

	while (dialog.exec() == QDialog::Accepted) {
		auto ok = false;
		const auto userId = target->text().trimmed().toULongLong(&ok);
		if (!ok || !userId) {
			QMessageBox::warning(
				&dialog,
				u"Неверный ID"_q,
				u"Введите числовой Telegram ID пользователя."_q);
			continue;
		}
		const auto banned = action->currentData().toBool();
		const auto note = reason->text().trimmed();
		auto guard = QPointer<QWidget>(parent);
		Extera::SupporterGifts::SetBanned(
			issuerId,
			userId,
			banned,
			note,
			[guard](bool success, const QString &result) {
				if (!guard) {
					return;
				}
				if (success) {
					QMessageBox::information(
						guard,
						u"Модерация MawGram"_q,
						result);
				} else {
					QMessageBox::warning(
						guard,
						u"Не удалось изменить статус"_q,
						result);
				}
			});
		return;
	}
}

} // namespace Info::PeerGifts
