#include "extera/maw_radial_menu.h"

#include "boxes/contacts_box.h"
#include "calls/calls_box_controller.h"
#include "core/application.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "extera/extera_config.h"
#include "extera/extera_feed.h"
#include "extera/extera_plugins_ui.h"
#include "extera/extera_streamer.h"
#include "extera/maw_glass.h"
#include "info/info_memento.h"
#include "info/stories/info_stories_widget.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_wallet.h"
#include "styles/style_window_main_menu.h"
#include "ui/boxes/confirm_box.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/style/style_core.h"
#include "ui/userpic_view.h"
#include "wallet/wallet_panel.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtGui/QImage>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainterPath>
#include <QtGui/QPainterPathStroker>
#include <algorithm>
#include <cmath>
#include <vector>

namespace Maw::RadialMenu {
namespace {

constexpr auto kPi = 3.14159265358979323846;

[[nodiscard]] double S(double px) {
	return double(style::ConvertScale(int(std::round(px))));
}

[[nodiscard]] double SpringEase(double t) {
	if (t <= 0.0) return 0.0;
	if (t >= 1.0) return 1.0;
	constexpr auto kZeta = 0.68;
	constexpr auto kOmega = 10.5;
	const auto wd = kOmega * std::sqrt(1.0 - kZeta * kZeta);
	const auto env = std::exp(-kZeta * kOmega * t);
	return 1.0 - env * (std::cos(wd * t) + (kZeta * kOmega / wd) * std::sin(wd * t));
}

// Light, crisp frosted-glass blur (~5px) so chats behind stay softly recognizable
[[nodiscard]] QImage CaptureLightBlurBackdrop(QWidget *parent) {
	if (!parent || parent->size().isEmpty()) {
		return QImage();
	}
	const auto pix = parent->grab();
	if (pix.isNull()) {
		return QImage();
	}
	const auto src = pix.toImage();
	const auto smallW = std::max(64, (parent->width() * 2) / 5);
	const auto smallH = std::max(64, (parent->height() * 2) / 5);
	auto img = src.scaled(
		smallW,
		smallH,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);

	const int w = img.width();
	const int h = img.height();
	constexpr int kR = 2;
	constexpr int kDiv = kR * 2 + 1;
	std::vector<uint32_t> tmp(size_t(w) * size_t(h));

	// Single horizontal + vertical pass for light, clean glass blur
	for (int y = 0; y < h; ++y) {
		const auto *row = reinterpret_cast<const uint32_t*>(img.constScanLine(y));
		uint32_t *dst = tmp.data() + size_t(y) * size_t(w);
		int rSum = 0, gSum = 0, bSum = 0;
		for (int dx = -kR; dx <= kR; ++dx) {
			const auto px = row[std::clamp(dx, 0, w - 1)];
			rSum += (px >> 16) & 0xFF;
			gSum += (px >> 8) & 0xFF;
			bSum += px & 0xFF;
		}
		for (int x = 0; x < w; ++x) {
			dst[x] = 0xFF000000u
				| (uint32_t(rSum / kDiv) << 16)
				| (uint32_t(gSum / kDiv) << 8)
				| uint32_t(bSum / kDiv);
			const auto pOut = row[std::clamp(x - kR, 0, w - 1)];
			const auto pIn = row[std::clamp(x + kR + 1, 0, w - 1)];
			rSum += int((pIn >> 16) & 0xFF) - int((pOut >> 16) & 0xFF);
			gSum += int((pIn >> 8) & 0xFF) - int((pOut >> 8) & 0xFF);
			bSum += int(pIn & 0xFF) - int(pOut & 0xFF);
		}
	}
	for (int x = 0; x < w; ++x) {
		int rSum = 0, gSum = 0, bSum = 0;
		for (int dy = -kR; dy <= kR; ++dy) {
			const auto px = tmp[size_t(std::clamp(dy, 0, h - 1)) * size_t(w) + size_t(x)];
			rSum += (px >> 16) & 0xFF;
			gSum += (px >> 8) & 0xFF;
			bSum += px & 0xFF;
		}
		for (int y = 0; y < h; ++y) {
			auto *dstRow = reinterpret_cast<uint32_t*>(img.scanLine(y));
			dstRow[x] = 0xFF000000u
				| (uint32_t(rSum / kDiv) << 16)
				| (uint32_t(gSum / kDiv) << 8)
				| uint32_t(bSum / kDiv);
			const auto pOut = tmp[size_t(std::clamp(y - kR, 0, h - 1)) * size_t(w) + size_t(x)];
			const auto pIn = tmp[size_t(std::clamp(y + kR + 1, 0, h - 1)) * size_t(w) + size_t(x)];
			rSum += int((pIn >> 16) & 0xFF) - int((pOut >> 16) & 0xFF);
			gSum += int((pIn >> 8) & 0xFF) - int((pOut >> 8) & 0xFF);
			bSum += int(pIn & 0xFF) - int(pOut & 0xFF);
		}
	}
	return img;
}

[[nodiscard]] QPainterPath ScallopedCookiePath(
		const QPointF &center,
		double radius,
		double amp,
		int lobes = 10) {
	constexpr auto kSteps = 120;
	QPainterPath path;
	for (int i = 0; i <= kSteps; ++i) {
		const auto a = (double(i) / kSteps) * 2.0 * kPi;
		const auto r = radius + amp * std::cos(lobes * a);
		const auto pt = QPointF(
			center.x() + r * std::cos(a),
			center.y() + r * std::sin(a));
		if (i == 0) {
			path.moveTo(pt);
		} else {
			path.lineTo(pt);
		}
	}
	path.closeSubpath();
	return path;
}

void PaintGlassSurface(
		QPainter &p,
		const QPainterPath &shape,
		const QRectF &bounds,
		const QColor &accent,
		bool dark,
		const style::Md3Palette &pal) {
	// Soft elevation shadow
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0, 0, 0, dark ? 64 : 26));
	p.drawPath(shape.translated(0, S(4)));

	// Translucent Liquid Glass base
	const auto baseCol = dark
		? QColor(24, 21, 28, 138)
		: QColor(255, 252, 254, 188);
	p.setBrush(baseCol);
	p.drawPath(shape);

	// Delicate top specular glass sheen
	QLinearGradient sheen(bounds.topLeft(), bounds.bottomRight());
	sheen.setColorAt(0.0, QColor(255, 255, 255, dark ? 34 : 90));
	sheen.setColorAt(0.45, QColor(255, 255, 255, dark ? 8 : 18));
	sheen.setColorAt(1.0, QColor(accent.red(), accent.green(), accent.blue(), dark ? 22 : 16));
	p.setBrush(sheen);
	p.drawPath(shape);

	// Continuous 1.15px hairline glass rim
	const auto borderCol = dark
		? QColor(255, 255, 255, 52)
		: QColor(pal.outline.red(), pal.outline.green(), pal.outline.blue(), 72);
	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(borderCol, 1.15));
	p.drawPath(shape);
}

class RadialMenuOverlay final : public Ui::RpWidget {
public:
	RadialMenuOverlay(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> controller);
	~RadialMenuOverlay() override = default;

	void openAnimated();
	void closeAnimated(bool instant = false);
	[[nodiscard]] bool isClosing() const { return _closing; }

protected:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	bool eventFilter(QObject *obj, QEvent *e) override;

private:
	struct RingItem {
		QString id;
		QString label;
		const style::icon *icon = nullptr; // nullptr for "more" 3-dot icon
		double angleRad = 0.0;
		bool toggled = false;
		double hover = 0.0;
		Fn<void()> action;
	};

	struct MoreItem {
		QString label;
		const style::icon *icon = nullptr;
		int badge = 0;
		Fn<void()> action;
	};

	struct AccountEntry {
		Main::Account *account = nullptr;
		QString name;
		bool current = false;
		bool isAdd = false;
		Ui::PeerUserpicView userpic;
	};

	void buildItems();
	void refreshDynamicStates();
	void rebuildAccounts();
	void updateHover(const QPointF &pos);
	void tickHover();

	[[nodiscard]] QPointF hubCenter() const;
	[[nodiscard]] QRectF hubRect() const;
	[[nodiscard]] QRectF acctChevronRect() const;
	[[nodiscard]] QRectF topBarRect() const;
	[[nodiscard]] QRectF topProfileRect() const;
	[[nodiscard]] QRectF quickNightRect() const;
	[[nodiscard]] QRectF quickStreamerRect() const;
	[[nodiscard]] QRectF moreCardRect() const;
	[[nodiscard]] QRectF accountsCardRect() const;
	[[nodiscard]] QPointF ringItemCenter(const RingItem &item, double progress) const;
	[[nodiscard]] double openProgress() const;

	not_null<Window::SessionController*> _controller;
	QImage _blurredBackdrop;
	Ui::PeerUserpicView _userpic;
	std::vector<RingItem> _ringItems;
	std::vector<MoreItem> _moreItems;
	std::vector<AccountEntry> _accounts;

	Ui::Animations::Simple _openAnim;
	Ui::Animations::Simple _hoverAnim;
	bool _closing = false;
	bool _moreOpen = false;
	bool _accountsOpen = false;

	int _hoveredRing = -1;
	int _pressedRing = -1;
	int _hoveredMoreRow = -1;
	int _hoveredAcctRow = -1;
	int _hoveredTop = 0; // 1=avatar, 2=chevron, 3=profileText, 4=night, 5=streamer
	double _avatarHover = 0.0;
};

QPointer<RadialMenuOverlay> &ActiveOverlay() {
	static QPointer<RadialMenuOverlay> instance;
	return instance;
}

RadialMenuOverlay::RadialMenuOverlay(
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> controller)
: Ui::RpWidget(parent)
, _controller(controller) {
	_blurredBackdrop = CaptureLightBlurBackdrop(parent);

	setAttribute(Qt::WA_NoSystemBackground, false);
	setAttribute(Qt::WA_TranslucentBackground, true);
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);
	setGeometry(parent->rect());
	parent->installEventFilter(this);

	buildItems();
	rebuildAccounts();

	Extera::GhostActiveValue(
	) | rpl::on_next([=](bool) {
		refreshDynamicStates();
		update();
	}, lifetime());

	Extera::Config::Instance().changes(
	) | rpl::on_next([=](const QString &key) {
		if (key == u"streamer_mode"_q) {
			refreshDynamicStates();
			update();
		}
	}, lifetime());

	show();
	raise();
	setFocus();
}

// Centered right over the top-left MawGram logo button
QPointF RadialMenuOverlay::hubCenter() const {
	return QPointF(S(42), S(38));
}

double RadialMenuOverlay::openProgress() const {
	const auto raw = std::clamp(_openAnim.value(_closing ? 0.0 : 1.0), 0.0, 1.0);
	if (_closing) {
		return raw * raw * (3.0 - 2.0 * raw);
	}
	return SpringEase(raw);
}

QRectF RadialMenuOverlay::hubRect() const {
	const auto c = hubCenter();
	const auto r = S(31);
	return QRectF(c.x() - r, c.y() - r, r * 2.0, r * 2.0);
}

QRectF RadialMenuOverlay::acctChevronRect() const {
	const auto c = hubCenter();
	const auto sz = S(22);
	return QRectF(c.x() + S(13), c.y() + S(13), sz, sz);
}

// Single unified top glass bar: [ Name / HoverLabel | Night | Streamer ]
QRectF RadialMenuOverlay::topBarRect() const {
	return QRectF(S(84), S(16), S(240), S(44));
}

QRectF RadialMenuOverlay::quickStreamerRect() const {
	const auto bar = topBarRect();
	const auto sz = S(32);
	return QRectF(bar.right() - S(6) - sz, bar.center().y() - sz * 0.5, sz, sz);
}

QRectF RadialMenuOverlay::quickNightRect() const {
	const auto stRect = quickStreamerRect();
	const auto sz = S(32);
	return QRectF(stRect.left() - S(4) - sz, stRect.top(), sz, sz);
}

QRectF RadialMenuOverlay::topProfileRect() const {
	const auto bar = topBarRect();
	const auto night = quickNightRect();
	return QRectF(bar.left(), bar.top(), night.left() - S(8) - bar.left(), bar.height());
}

QRectF RadialMenuOverlay::moreCardRect() const {
	const auto rowH = S(36);
	const auto pad = S(6);
	const auto h = pad * 2.0 + double(_moreItems.size()) * rowH;
	return QRectF(S(204), S(68), S(214), h);
}

QRectF RadialMenuOverlay::accountsCardRect() const {
	const auto rowH = S(36);
	const auto pad = S(6);
	const auto h = pad * 2.0 + double(_accounts.size()) * rowH;
	return QRectF(S(84), S(68), S(214), h);
}

QPointF RadialMenuOverlay::ringItemCenter(const RingItem &item, double progress) const {
	const auto c = hubCenter();
	const auto r = S(124) * progress;
	return QPointF(
		c.x() + std::cos(item.angleRad) * r,
		c.y() + std::sin(item.angleRad) * r);
}

void RadialMenuOverlay::buildItems() {
	_ringItems.clear();
	_moreItems.clear();

	const auto controller = _controller;
	const auto session = &controller->session();
	const auto user = session->user();
	const auto isRu = tr::lng_menu_settings(tr::now).contains(QChar(0x041D))
		|| tr::lng_menu_settings(tr::now).contains(QChar(0x043D));

	// 5 crisp main actions inside ONE unified glass quarter-ring
	_ringItems.push_back({
		.id = u"more"_q,
		.label = isRu ? u"Ещё функции"_q : u"More"_q,
		.icon = nullptr,
		.action = [=] {
			_accountsOpen = false;
			_moreOpen = !_moreOpen;
			refreshDynamicStates();
			update();
		},
	});
	_ringItems.push_back({
		.id = u"profile"_q,
		.label = tr::lng_menu_my_profile(tr::now),
		.icon = &st::menuIconProfile,
		.action = [=] {
			closeAnimated(true);
			controller->showSection(Info::Stories::MakeMyProfile(user));
		},
	});
	_ringItems.push_back({
		.id = u"settings"_q,
		.label = tr::lng_menu_settings(tr::now),
		.icon = &st::menuIconSettings,
		.action = [=] {
			closeAnimated(true);
			controller->showSettings();
		},
	});
	_ringItems.push_back({
		.id = u"ghost"_q,
		.label = tr::lng_exd_ayu_ghost_mode(tr::now),
		.icon = &st::menuIconStealth,
		.toggled = Extera::GhostActive(),
		.action = [=] {
			Extera::SetGhostAll(!Extera::GhostActive());
			refreshDynamicStates();
			update();
		},
	});
	_ringItems.push_back({
		.id = u"saved"_q,
		.label = tr::lng_saved_messages(tr::now),
		.icon = &st::menuIconSavedMessages,
		.action = [=] {
			closeAnimated(true);
			controller->showPeerHistory(user);
		},
	});

	const auto startDeg = 16.0;
	const auto endDeg = 88.0;
	for (size_t i = 0; i < _ringItems.size(); ++i) {
		const auto t = double(i) / double(_ringItems.size() - 1);
		_ringItems[i].angleRad = (startDeg + t * (endDeg - startDeg)) * kPi / 180.0;
	}

	// Secondary items in clean vertical Glass "More" card
	_moreItems.push_back({
		.label = tr::lng_extera_plugins(tr::now),
		.icon = &st::exteraIconPlugins,
		.action = [=] {
			closeAnimated(true);
			Extera::Plugins::ShowPluginsWindow(controller);
		},
	});
	_moreItems.push_back({
		.label = tr::lng_extera_feed(tr::now),
		.icon = &st::exdMenuIconFeed,
		.badge = Extera::FeedUnreadCount(session),
		.action = [=] {
			closeAnimated(true);
			Extera::ShowChannelFeed(controller);
		},
	});
	_moreItems.push_back({
		.label = tr::lng_menu_contacts(tr::now),
		.icon = &st::menuIconUserShow,
		.action = [=] {
			closeAnimated(true);
			controller->show(PrepareContactsBox(controller));
		},
	});
	_moreItems.push_back({
		.label = tr::lng_menu_calls(tr::now),
		.icon = &st::menuIconPhone,
		.action = [=] {
			closeAnimated(true);
			::Calls::ShowCallsBox(controller);
		},
	});
	_moreItems.push_back({
		.label = tr::lng_create_group_title(tr::now),
		.icon = &st::menuIconGroups,
		.action = [=] {
			closeAnimated(true);
			controller->showNewGroup();
		},
	});
	_moreItems.push_back({
		.label = tr::lng_create_channel_title(tr::now),
		.icon = &st::menuIconChannel,
		.action = [=] {
			closeAnimated(true);
			controller->showNewChannel();
		},
	});
	if (session->appConfig().walletAvailable()) {
		_moreItems.push_back({
			.label = tr::lng_wallet_menu(tr::now),
			.icon = &st::walletMenuIcon,
			.action = [=] {
				closeAnimated(true);
				controller->window().hideSettingsAndLayer();
				Wallet::ShowWallet(session);
			},
		});
	}
}

void RadialMenuOverlay::refreshDynamicStates() {
	for (auto &it : _ringItems) {
		if (it.id == u"ghost"_q) {
			it.toggled = Extera::GhostActive();
		} else if (it.id == u"more"_q) {
			it.toggled = _moreOpen;
		}
	}
	if (_moreItems.size() > 1) {
		_moreItems[1].badge = Extera::FeedUnreadCount(&_controller->session());
	}
}

void RadialMenuOverlay::rebuildAccounts() {
	_accounts.clear();
	const auto currentAccount = &_controller->session().account();
	for (const auto account : Core::App().domain().orderedAccounts()) {
		if (!account || !account->sessionExists()) {
			continue;
		}
		AccountEntry entry;
		entry.account = account;
		entry.name = account->session().user()->name();
		entry.current = (account == currentAccount);
		_accounts.push_back(std::move(entry));
	}
	const auto isRu = tr::lng_menu_settings(tr::now).contains(QChar(0x041D))
		|| tr::lng_menu_settings(tr::now).contains(QChar(0x043D));
	AccountEntry addEntry;
	addEntry.name = isRu ? u"Добавить аккаунт"_q : u"Add account"_q;
	addEntry.isAdd = true;
	_accounts.push_back(std::move(addEntry));
}

void RadialMenuOverlay::openAnimated() {
	_closing = false;
	_openAnim.start([=] { update(); }, 0.0, 1.0, 320, anim::linear);
}

void RadialMenuOverlay::closeAnimated(bool instant) {
	if (_closing && !instant) {
		return;
	}
	_closing = true;
	_moreOpen = false;
	_accountsOpen = false;
	if (instant) {
		hide();
		deleteLater();
		return;
	}
	const auto cur = _openAnim.value(1.0);
	_openAnim.start(
		[=] {
			update();
			if (!_openAnim.animating() && _closing) {
				hide();
				deleteLater();
			}
		},
		cur,
		0.0,
		200,
		anim::easeOutCubic);
}

void RadialMenuOverlay::tickHover() {
	bool changed = false;
	const auto step = [&](double &val, bool target) {
		const auto dst = target ? 1.0 : 0.0;
		if (std::abs(val - dst) > 0.005) {
			val += (dst - val) * 0.28;
			if (std::abs(val - dst) <= 0.01) {
				val = dst;
			}
			changed = true;
		}
	};
	for (size_t i = 0; i < _ringItems.size(); ++i) {
		step(_ringItems[i].hover, int(i) == _hoveredRing);
	}
	step(_avatarHover, _hoveredTop == 1);
	if (changed) {
		update();
	}
}

void RadialMenuOverlay::updateHover(const QPointF &pos) {
	const auto prevRing = _hoveredRing;
	const auto prevMore = _hoveredMoreRow;
	const auto prevAcct = _hoveredAcctRow;
	const auto prevTop = _hoveredTop;

	_hoveredRing = -1;
	_hoveredMoreRow = -1;
	_hoveredAcctRow = -1;
	_hoveredTop = 0;

	if (_accountsOpen && accountsCardRect().contains(pos)) {
		const auto r = accountsCardRect();
		const auto idx = int((pos.y() - r.top() - S(6)) / S(36));
		if (idx >= 0 && idx < int(_accounts.size())) {
			_hoveredAcctRow = idx;
		}
	} else if (_moreOpen && moreCardRect().contains(pos)) {
		const auto r = moreCardRect();
		const auto idx = int((pos.y() - r.top() - S(6)) / S(36));
		if (idx >= 0 && idx < int(_moreItems.size())) {
			_hoveredMoreRow = idx;
		}
	} else if (acctChevronRect().contains(pos)) {
		_hoveredTop = 2;
	} else if (hubRect().contains(pos)) {
		_hoveredTop = 1;
	} else if (quickNightRect().contains(pos)) {
		_hoveredTop = 4;
	} else if (quickStreamerRect().contains(pos)) {
		_hoveredTop = 5;
	} else if (topProfileRect().contains(pos)) {
		_hoveredTop = 3;
	} else {
		const auto prog = openProgress();
		const auto hitRad = S(22);
		for (int i = 0; i < int(_ringItems.size()); ++i) {
			const auto c = ringItemCenter(_ringItems[i], prog);
			const auto dx = pos.x() - c.x();
			const auto dy = pos.y() - c.y();
			if (dx * dx + dy * dy <= hitRad * hitRad) {
				_hoveredRing = i;
				break;
			}
		}
	}

	const auto overInteractive = (_hoveredRing >= 0)
		|| (_hoveredMoreRow >= 0)
		|| (_hoveredAcctRow >= 0)
		|| (_hoveredTop > 0);
	setCursor(overInteractive ? style::cur_pointer : style::cur_default);

	if (prevRing != _hoveredRing
		|| prevMore != _hoveredMoreRow
		|| prevAcct != _hoveredAcctRow
		|| prevTop != _hoveredTop) {
		if (!_hoverAnim.animating()) {
			_hoverAnim.start([=] { tickHover(); }, 0.0, 1.0, 220, anim::linear);
		}
		update();
	}
}

void RadialMenuOverlay::mouseMoveEvent(QMouseEvent *e) {
	updateHover(e->position());
}

void RadialMenuOverlay::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		closeAnimated();
		return;
	}
	updateHover(e->position());
	_pressedRing = _hoveredRing;
}

void RadialMenuOverlay::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	updateHover(e->position());
	const auto pressed = _pressedRing;
	_pressedRing = -1;

	if (_accountsOpen && accountsCardRect().contains(e->position())) {
		if (_hoveredAcctRow >= 0 && _hoveredAcctRow < int(_accounts.size())) {
			const auto &acc = _accounts[_hoveredAcctRow];
			if (acc.isAdd) {
				const auto env = _controller->session().account().mtp().environment();
				closeAnimated(true);
				Core::App().domain().addActivated(env);
			} else if (acc.account && !acc.current) {
				const auto a = acc.account;
				closeAnimated(true);
				Core::App().domain().maybeActivate(a);
			} else {
				_accountsOpen = false;
				update();
			}
		}
		return;
	}

	if (_moreOpen && moreCardRect().contains(e->position())) {
		if (_hoveredMoreRow >= 0 && _hoveredMoreRow < int(_moreItems.size())) {
			if (_moreItems[_hoveredMoreRow].action) {
				_moreItems[_hoveredMoreRow].action();
			}
		}
		return;
	}

	if (_hoveredTop == 2) {
		_moreOpen = false;
		_accountsOpen = !_accountsOpen;
		refreshDynamicStates();
		update();
		return;
	}
	if (_hoveredTop == 1) {
		closeAnimated();
		return;
	}
	if (_hoveredTop == 3) {
		const auto controller = _controller;
		const auto user = controller->session().user();
		closeAnimated(true);
		controller->showSection(Info::Stories::MakeMyProfile(user));
		return;
	}
	if (_hoveredTop == 4) {
		if (Window::Theme::Background()->editingTheme()) {
			closeAnimated(true);
			_controller->show(Ui::MakeInformBox(
				tr::lng_theme_editor_cant_change_theme()));
			return;
		}
		Window::Theme::ToggleNightModeWithConfirmation(
			&_controller->window(),
			[=] {
				Window::Theme::ToggleNightMode();
				Window::Theme::KeepApplied();
			});
		update();
		return;
	}
	if (_hoveredTop == 5) {
		Extera::Config::Instance().setBool(
			u"streamer_mode"_q,
			!Extera::Streamer::Active());
		update();
		return;
	}
	if (_hoveredRing >= 0 && _hoveredRing == pressed) {
		if (_ringItems[_hoveredRing].action) {
			_ringItems[_hoveredRing].action();
		}
		return;
	}

	closeAnimated();
}

void RadialMenuOverlay::keyPressEvent(QKeyEvent *e) {
	if (e->key() == Qt::Key_Escape) {
		if (_moreOpen || _accountsOpen) {
			_moreOpen = false;
			_accountsOpen = false;
			refreshDynamicStates();
			update();
		} else {
			closeAnimated();
		}
		e->accept();
		return;
	}
	Ui::RpWidget::keyPressEvent(e);
}

bool RadialMenuOverlay::eventFilter(QObject *obj, QEvent *e) {
	if (obj == parentWidget() && e->type() == QEvent::Resize) {
		setGeometry(parentWidget()->rect());
		update();
	}
	return Ui::RpWidget::eventFilter(obj, e);
}

void RadialMenuOverlay::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	auto hq = PainterHighQualityEnabler(p);

	const auto dark = Window::Theme::IsNightMode();
	const auto pal = style::CurrentMd3Palette(dark);
	const auto accent = Maw::Glass::AccentColor();
	const auto raw = std::clamp(_openAnim.value(_closing ? 0.0 : 1.0), 0.0, 1.0);
	const auto prog = openProgress();
	const auto c = hubCenter();
	const auto fgColor = dark ? QColor(246, 242, 245) : QColor(30, 25, 28);
	const auto subColor = dark
		? QColor(pal.primary.red(), pal.primary.green(), pal.primary.blue(), 240)
		: QColor(pal.primary.red(), pal.primary.green(), pal.primary.blue(), 245);

	// 1. Light, crisp frosted backdrop (no muddy soup!)
	if (raw > 0.005) {
		if (!_blurredBackdrop.isNull()) {
			p.save();
			p.setOpacity(raw * 0.88);
			p.setRenderHint(QPainter::SmoothPixmapTransform, true);
			p.drawImage(rect(), _blurredBackdrop);
			p.restore();
		}
		auto dim = dark ? QColor(10, 9, 13) : QColor(242, 237, 240);
		dim.setAlpha(int(std::round((dark ? 104.0 : 76.0) * raw)));
		p.fillRect(rect(), dim);
	}

	// 2. ONE Unified Sculptural Frosted Glass Quarter-Ring (QPainterPathStroker = seamless rounded ends!)
	if (raw > 0.04) {
		const auto ringR = S(124) * prog;
		const auto bandW = S(50);
		const auto arcRect = QRectF(c.x() - ringR, c.y() - ringR, ringR * 2.0, ringR * 2.0);
		QPainterPath centerArc;
		// Qt arc angles: -16 deg (just right of top) sweeping -72 deg down to -88 deg (bottom)
		centerArc.arcMoveTo(arcRect, -16.0);
		centerArc.arcTo(arcRect, -16.0, -72.0);

		QPainterPathStroker stroker;
		stroker.setWidth(bandW);
		stroker.setCapStyle(Qt::RoundCap);
		stroker.setJoinStyle(Qt::RoundJoin);
		const auto ringShape = stroker.createStroke(centerArc);

		p.save();
		p.setOpacity(std::clamp(raw * 1.2, 0.0, 1.0));
		PaintGlassSurface(p, ringShape, ringShape.boundingRect(), accent, dark, pal);

		// 5 clean icons inside the unified glass ring
		for (int i = 0; i < int(_ringItems.size()); ++i) {
			const auto &it = _ringItems[i];
			const auto icPos = ringItemCenter(it, prog);
			const auto btnSz = S(38) * (1.0 + 0.08 * it.hover);
			const auto btnRect = QRectF(icPos.x() - btnSz * 0.5, icPos.y() - btnSz * 0.5, btnSz, btnSz);

			if (it.toggled) {
				p.setPen(Qt::NoPen);
				p.setBrush(pal.primary);
				p.drawEllipse(btnRect);
			} else if (it.hover > 0.02) {
				p.setPen(Qt::NoPen);
				p.setBrush(QColor(
					dark ? 255 : accent.red(),
					dark ? 255 : accent.green(),
					dark ? 255 : accent.blue(),
					int(std::round((dark ? 44.0 : 62.0) * it.hover))));
				p.drawEllipse(btnRect);
			}

			const auto iconColor = it.toggled ? pal.onPrimary : fgColor;
			if (it.icon) {
				const auto iw = it.icon->width();
				const auto ih = it.icon->height();
				it.icon->paint(
					p,
					int(std::round(icPos.x() - iw * 0.5)),
					int(std::round(icPos.y() - ih * 0.5)),
					width(),
					iconColor);
			} else {
				// Clean 3-dot "More" icon
				p.setPen(Qt::NoPen);
				p.setBrush(iconColor);
				const auto dotR = S(2.1);
				const auto gap = S(6.5);
				p.drawEllipse(QPointF(icPos.x() - gap, icPos.y()), dotR, dotR);
				p.drawEllipse(QPointF(icPos.x(), icPos.y()), dotR, dotR);
				p.drawEllipse(QPointF(icPos.x() + gap, icPos.y()), dotR, dotR);
			}
		}
		p.restore();
	}

	// 3. Center Cookie Avatar right on top of the MawGram logo
	if (raw > 0.01) {
		const auto hubScale = (0.60 + 0.40 * prog) * (1.0 + 0.05 * _avatarHover);
		p.save();
		p.setOpacity(std::clamp(raw * 1.5, 0.0, 1.0));
		p.translate(c);
		p.scale(hubScale, hubScale);

		const auto cookie = ScallopedCookiePath(QPointF(0, 0), S(28), S(2.1), 10);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, dark ? 86 : 36));
		p.drawPath(cookie.translated(0, S(3)));

		const auto avaSize = int(S(62));
		const auto avaHalf = avaSize * 0.5;
		p.save();
		p.setClipPath(cookie);
		_controller->session().user()->paintUserpic(
			p,
			_userpic,
			int(-avaHalf),
			int(-avaHalf),
			avaSize);
		p.restore();

		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(QColor(accent.red(), accent.green(), accent.blue(), 195), 1.6));
		p.drawPath(cookie);

		if (Extera::GhostActive()) {
			const auto gr = QRectF(S(11), -S(28), S(18), S(18));
			p.setPen(Qt::NoPen);
			p.setBrush(pal.primary);
			p.drawEllipse(gr);
		}
		p.restore();

		// Tiny account-switcher chevron
		if (raw > 0.25) {
			const auto cr = acctChevronRect();
			QPainterPath cp;
			cp.addEllipse(cr);
			p.save();
			p.setOpacity(std::clamp((raw - 0.25) / 0.75, 0.0, 1.0));
			PaintGlassSurface(p, cp, cr, accent, dark, pal);
			p.setPen(QPen(fgColor, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			const auto cx = cr.center().x();
			const auto cy = cr.center().y();
			const auto d = S(3.4);
			QPainterPath chev;
			if (_accountsOpen) {
				chev.moveTo(cx - d, cy + d * 0.45);
				chev.lineTo(cx, cy - d * 0.55);
				chev.lineTo(cx + d, cy + d * 0.45);
			} else {
				chev.moveTo(cx - d, cy - d * 0.45);
				chev.lineTo(cx, cy + d * 0.55);
				chev.lineTo(cx + d, cy - d * 0.45);
			}
			p.drawPath(chev);
			p.restore();
		}
	}

	// 4. Single Unified Top Glass Bar (Name + Live Label | Night | Streamer)
	if (raw > 0.12) {
		const auto alpha = std::clamp((raw - 0.12) / 0.88, 0.0, 1.0);
		p.save();
		p.setOpacity(alpha);
		p.translate(-S(14) * (1.0 - alpha), 0);

		const auto bar = topBarRect();
		QPainterPath barPath;
		barPath.addRoundedRect(bar, S(22), S(22));
		PaintGlassSurface(p, barPath, bar, accent, dark, pal);

		// Name + live hover label
		const auto profRect = topProfileRect();
		auto nameFont = st::semiboldFont->f;
		nameFont.setPixelSize(int(S(13.5)));
		p.setFont(nameFont);
		p.setPen(fgColor);
		const auto nr = QRectF(profRect.left() + S(14), bar.top() + S(5), profRect.width() - S(16), S(17));
		p.drawText(nr, Qt::AlignLeft | Qt::AlignVCenter,
			QFontMetricsF(nameFont).elidedText(_controller->session().user()->name(), Qt::ElideRight, nr.width()));

		const auto isRu = tr::lng_menu_settings(tr::now).contains(QChar(0x041D))
			|| tr::lng_menu_settings(tr::now).contains(QChar(0x043D));
		QString sub = isRu ? u"Мой профиль"_q : u"My Profile"_q;
		if (_hoveredRing >= 0 && _hoveredRing < int(_ringItems.size())) {
			const auto &it = _ringItems[_hoveredRing];
			sub = it.label;
			if (it.id == u"ghost"_q) {
				sub += Extera::GhostActive()
					? (isRu ? u" · Вкл"_q : u" · On"_q)
					: (isRu ? u" · Выкл"_q : u" · Off"_q);
			}
		} else if (_hoveredTop == 4) {
			sub = dark ? (isRu ? u"Ночная тема · Вкл"_q : u"Night Mode · On"_q)
				: (isRu ? u"Светлая тема · Вкл"_q : u"Light Mode · On"_q);
		} else if (_hoveredTop == 5) {
			sub = Extera::Streamer::Active()
				? (isRu ? u"Стример · Вкл"_q : u"Streamer · On"_q)
				: (isRu ? u"Стример · Выкл"_q : u"Streamer · Off"_q);
		} else if (_hoveredTop == 2) {
			sub = isRu ? u"Аккаунты"_q : u"Accounts"_q;
		} else if (_hoveredTop == 1) {
			sub = isRu ? u"Закрыть меню"_q : u"Close menu"_q;
		}

		auto subFont = st::normalFont->f;
		subFont.setPixelSize(int(S(11)));
		p.setFont(subFont);
		p.setPen(subColor);
		const auto sr = QRectF(profRect.left() + S(14), bar.top() + S(23), profRect.width() - S(16), S(15));
		p.drawText(sr, Qt::AlignLeft | Qt::AlignVCenter,
			QFontMetricsF(subFont).elidedText(sub, Qt::ElideRight, sr.width()));

		// Vertical hairline divider inside the bar
		const auto divX = quickNightRect().left() - S(6);
		p.setPen(QPen(dark ? QColor(255, 255, 255, 36) : QColor(0, 0, 0, 28), 1.0));
		p.drawLine(QPointF(divX, bar.top() + S(11)), QPointF(divX, bar.bottom() - S(11)));

		// Integrated Night & Streamer icon buttons
		auto drawTopIcon = [&](const QRectF &qr, const style::icon &ic, bool active, bool hovered) {
			p.setPen(Qt::NoPen);
			if (active) {
				p.setBrush(pal.primary);
				p.drawEllipse(qr);
			} else if (hovered) {
				p.setBrush(QColor(255, 255, 255, dark ? 34 : 110));
				p.drawEllipse(qr);
			}
			ic.paint(
				p,
				int(std::round(qr.center().x() - ic.width() * 0.5)),
				int(std::round(qr.center().y() - ic.height() * 0.5)),
				width(),
				active ? pal.onPrimary : fgColor);
		};
		drawTopIcon(quickNightRect(), st::menuIconNightMode, dark, _hoveredTop == 4);
		drawTopIcon(quickStreamerRect(), st::menuIconUserHide, Extera::Streamer::Active(), _hoveredTop == 5);
		p.restore();
	}

	// 5. Clean Vertical Glass "More" Card
	if (_moreOpen) {
		const auto card = moreCardRect();
		QPainterPath cp;
		cp.addRoundedRect(card, S(18), S(18));
		p.save();
		PaintGlassSurface(p, cp, card, accent, dark, pal);

		auto rf = st::normalFont->f;
		rf.setPixelSize(int(S(13)));
		const auto rowH = S(36);
		for (int i = 0; i < int(_moreItems.size()); ++i) {
			const auto &mi = _moreItems[i];
			const auto rr = QRectF(card.left() + S(6), card.top() + S(6) + i * rowH, card.width() - S(12), rowH - S(2));
			if (i == _hoveredMoreRow) {
				p.setPen(Qt::NoPen);
				p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), dark ? 64 : 52));
				p.drawRoundedRect(rr, S(11), S(11));
			}
			if (mi.icon) {
				mi.icon->paint(
					p,
					int(rr.left() + S(9)),
					int(std::round(rr.center().y() - mi.icon->height() * 0.5)),
					width(),
					fgColor);
			}
			auto textRight = rr.right() - S(10);
			if (mi.badge > 0) {
				const auto txt = (mi.badge > 99) ? u"99+"_q : QString::number(mi.badge);
				auto bf = st::semiboldFont->f;
				bf.setPixelSize(std::max(9, int(S(10))));
				const auto bw = std::max(S(20), QFontMetricsF(bf).horizontalAdvance(txt) + S(10));
				const auto bh = S(18);
				const auto br = QRectF(rr.right() - S(8) - bw, rr.center().y() - bh * 0.5, bw, bh);
				p.setPen(Qt::NoPen);
				p.setBrush(pal.primary);
				p.drawRoundedRect(br, bh * 0.5, bh * 0.5);
				p.setFont(bf);
				p.setPen(pal.onPrimary);
				p.drawText(br, Qt::AlignCenter, txt);
				textRight = br.left() - S(6);
			}
			p.setFont(rf);
			p.setPen(fgColor);
			const auto tr = QRectF(rr.left() + S(38), rr.top(), textRight - (rr.left() + S(38)), rr.height());
			p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
				QFontMetricsF(rf).elidedText(mi.label, Qt::ElideRight, tr.width()));
		}
		p.restore();
	}

	// 6. Clean Vertical Glass Accounts Card
	if (_accountsOpen) {
		const auto card = accountsCardRect();
		QPainterPath cp;
		cp.addRoundedRect(card, S(18), S(18));
		p.save();
		PaintGlassSurface(p, cp, card, accent, dark, pal);

		auto rf = st::normalFont->f;
		rf.setPixelSize(int(S(13)));
		const auto rowH = S(36);
		for (int i = 0; i < int(_accounts.size()); ++i) {
			auto &acc = _accounts[i];
			const auto rr = QRectF(card.left() + S(6), card.top() + S(6) + i * rowH, card.width() - S(12), rowH - S(2));
			if (i == _hoveredAcctRow || acc.current) {
				p.setPen(Qt::NoPen);
				p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), acc.current ? 72 : 50));
				p.drawRoundedRect(rr, S(11), S(11));
			}
			const auto aSz = int(S(24));
			const auto aRect = QRectF(rr.left() + S(7), rr.center().y() - aSz * 0.5, aSz, aSz);
			if (acc.isAdd) {
				p.setPen(Qt::NoPen);
				p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 66));
				p.drawEllipse(aRect);
				p.setPen(fgColor);
				p.setFont(st::semiboldFont);
				p.drawText(aRect, Qt::AlignCenter, u"+"_q);
			} else if (acc.account && acc.account->sessionExists()) {
				p.save();
				QPainterPath ac;
				ac.addEllipse(aRect);
				p.setClipPath(ac);
				acc.account->session().user()->paintUserpic(
					p,
					acc.userpic,
					int(aRect.left()),
					int(aRect.top()),
					aSz);
				p.restore();
			}
			p.setFont(acc.current ? st::semiboldFont->f : rf);
			p.setPen(fgColor);
			const auto tr = QRectF(aRect.right() + S(9), rr.top(), rr.right() - aRect.right() - S(14), rr.height());
			p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
				QFontMetricsF(rf).elidedText(acc.name, Qt::ElideRight, tr.width()));
		}
		p.restore();
	}
}

} // namespace

bool Enabled() {
	return Extera::Bool(u"maw_radial_menu"_q);
}

bool IsOpen(QWidget *parent) {
	const auto cur = ActiveOverlay();
	return cur && (!parent || cur->parentWidget() == parent) && !cur->isClosing();
}

void Toggle(QWidget *parent, Window::SessionController *controller) {
	if (!parent || !controller) {
		return;
	}
	if (auto cur = ActiveOverlay()) {
		if (!cur->isClosing()) {
			cur->closeAnimated();
			return;
		}
		cur->closeAnimated(true);
	}
	const auto overlay = new RadialMenuOverlay(parent, controller);
	ActiveOverlay() = overlay;
	overlay->openAnimated();
}

void Close(QWidget *parent, bool instant) {
	if (auto cur = ActiveOverlay()) {
		if (!parent || cur->parentWidget() == parent) {
			cur->closeAnimated(instant);
		}
	}
}

} // namespace Maw::RadialMenu
