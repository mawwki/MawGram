#include "extera/maw_litegram.h"

#include "extera/extera_config.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

namespace Maw::LiteGram {

bool HideWallet() {
	return Extera::Bool(u"maw_lite_hide_wallet"_q);
}

bool HideStars() {
	return Extera::Bool(u"maw_lite_hide_stars"_q);
}

bool HideGifts() {
	return Extera::Bool(u"maw_lite_hide_gifts"_q);
}

bool HidePremium() {
	return Extera::Bool(u"maw_lite_hide_premium"_q);
}

bool HideBusiness() {
	return Extera::Bool(u"maw_lite_hide_business"_q);
}

bool HideCalls() {
	return Extera::Bool(u"maw_lite_hide_calls"_q);
}

bool HideContacts() {
	return Extera::Bool(u"maw_lite_hide_contacts"_q);
}

bool HideCreate() {
	return Extera::Bool(u"maw_lite_hide_create"_q);
}

bool HideEmojiBtn() {
	return Extera::Bool(u"maw_lite_hide_emoji_btn"_q);
}

bool HideAttachBtn() {
	return Extera::Bool(u"maw_lite_hide_attach_btn"_q);
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"LiteGram — убрать лишние кнопки"_q));
		box->setWidth(st::boxWideWidth);

		const auto content = box->verticalLayout();

		const auto addToggle = [&](const QString &title, const QString &key) {
			const auto btn = content->add(object_ptr<Ui::SettingsButton>(
				content,
				rpl::single(title),
				st::settingsButtonNoIcon));
			btn->toggleOn(Extera::Config::Instance().boolChanges(key));
			btn->toggledChanges() | rpl::on_next([=](bool value) {
				if (Extera::Bool(key) != value) {
					Extera::Config::Instance().setBool(key, value);
				}
			}, btn->lifetime());
		};

		// Quick presets.
		const auto hideMoneyBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Скрыть всё про деньги и промо (1 клик)"_q),
			st::settingsButtonNoIcon));
		hideMoneyBtn->setClickedCallback([=] {
			auto &cfg = Extera::Config::Instance();
			cfg.setBool(u"maw_lite_hide_wallet"_q, true);
			cfg.setBool(u"maw_lite_hide_stars"_q, true);
			cfg.setBool(u"maw_lite_hide_gifts"_q, true);
			cfg.setBool(u"maw_lite_hide_premium"_q, true);
			cfg.setBool(u"maw_lite_hide_business"_q, true);
		});

		const auto resetBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Показать все кнопки обратно"_q),
			st::settingsButtonNoIcon));
		resetBtn->setClickedCallback([=] {
			auto &cfg = Extera::Config::Instance();
			for (const auto &k : {
				u"maw_lite_hide_wallet"_q,
				u"maw_lite_hide_stars"_q,
				u"maw_lite_hide_gifts"_q,
				u"maw_lite_hide_premium"_q,
				u"maw_lite_hide_business"_q,
				u"maw_lite_hide_calls"_q,
				u"maw_lite_hide_contacts"_q,
				u"maw_lite_hide_create"_q,
				u"maw_lite_hide_emoji_btn"_q,
				u"maw_lite_hide_attach_btn"_q,
			}) {
				cfg.setBool(k, false);
			}
		});

		Ui::AddSubsectionTitle(content, rpl::single(u"Деньги, звёзды и промо"_q));
		addToggle(u"Скрыть «Кошелёк» и TON (Деньги)"_q, u"maw_lite_hide_wallet"_q);
		addToggle(u"Скрыть «Звёзды Telegram»"_q, u"maw_lite_hide_stars"_q);
		addToggle(u"Скрыть кнопки «Подарки» (в чате и настройках)"_q, u"maw_lite_hide_gifts"_q);
		addToggle(u"Скрыть «Telegram Premium» в настройках"_q, u"maw_lite_hide_premium"_q);
		addToggle(u"Скрыть «Telegram Business» в настройках"_q, u"maw_lite_hide_business"_q);

		Ui::AddSubsectionTitle(content, rpl::single(u"Боковое меню"_q));
		addToggle(u"Скрыть «Звонки» в меню"_q, u"maw_lite_hide_calls"_q);
		addToggle(u"Скрыть «Контакты» в меню"_q, u"maw_lite_hide_contacts"_q);
		addToggle(u"Скрыть «Создать группу / канал» в меню"_q, u"maw_lite_hide_create"_q);

		Ui::AddSubsectionTitle(content, rpl::single(u"Чаты и поле ввода"_q));
		addToggle(u"Скрыть «Истории» в списке чатов"_q, u"hide_stories"_q);
		addToggle(u"Скрыть кнопку эмодзи/стикеров в поле ввода"_q, u"maw_lite_hide_emoji_btn"_q);
		addToggle(u"Скрыть кнопку вложений (скрепка) в поле ввода"_q, u"maw_lite_hide_attach_btn"_q);

		Ui::AddDividerText(
			content,
			rpl::single(u"Убирает лишние кнопки из бокового меню, настроек и поля ввода сообщений для максимально чистого интерфейса."_q));

		box->addButton(rpl::single(u"Готово"_q), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Maw::LiteGram
