#pragma once

#include <QtCore/QRect>
#include <QtCore/QString>

class QPainter;
class QWidget;

namespace Window {
class SessionController;
} // namespace Window

namespace Maw::VideoBg {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool Active();
[[nodiscard]] QString VideoPath();
[[nodiscard]] int DimPercent();
[[nodiscard]] int BlurStrength();
[[nodiscard]] int SpeedPercent();
[[nodiscard]] int TargetFps();
[[nodiscard]] int FitMode();
[[nodiscard]] int ZoomPercent();
[[nodiscard]] int TintPercent();
[[nodiscard]] int SaturationPercent();
[[nodiscard]] bool FlipHorizontal();
[[nodiscard]] bool PauseWhenInactive();

void Reload();

bool Paint(
	QPainter &p,
	const QWidget *widget,
	const QRect &rect,
	bool forceBlur = false);

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Maw::VideoBg
