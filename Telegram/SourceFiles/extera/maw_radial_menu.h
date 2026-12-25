#pragma once

class QWidget;

namespace Window {
class SessionController;
} // namespace Window

namespace Maw::RadialMenu {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool IsOpen(QWidget *parent);
void Toggle(QWidget *parent, Window::SessionController *controller);
void Close(QWidget *parent, bool instant = false);

} // namespace Maw::RadialMenu
