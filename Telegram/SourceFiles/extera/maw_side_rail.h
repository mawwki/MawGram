#pragma once

#include "ui/style/style_core_icon.h"

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Maw::SideRail {

struct ItemDef {
	QString id;
	QString title;
	const style::icon *icon = nullptr;
};

[[nodiscard]] const std::vector<ItemDef> &AllItems();
[[nodiscard]] const ItemDef *FindItem(const QString &id);
[[nodiscard]] QStringList ActiveIds();

[[nodiscard]] int NavPosition(); // 0 = top (above folders), 1 = bottom (below folders), 2 = hidden
[[nodiscard]] bool ShowMenuButton();
[[nodiscard]] bool ShowThemeToggle();
[[nodiscard]] bool ShowEditButton();
[[nodiscard]] bool Compact();
[[nodiscard]] int ItemHeight();

void TriggerItem(
	not_null<Window::SessionController*> controller,
	const QString &id);

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Maw::SideRail
