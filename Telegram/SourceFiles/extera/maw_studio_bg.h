#pragma once

#include "base/basic_types.h"

#include <QtCore/QRect>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

class QPainter;
class QWidget;

namespace Window {
class SessionController;
} // namespace Window

namespace Maw::StudioBg {

inline constexpr int kCount = 6;
inline constexpr int kStyleOff = 0;
inline constexpr int kStyleRandom = -1;

// Configured style: -1 = Auto (random on launch), 0 = Off, 1..6 = specific preset.
[[nodiscard]] int SelectedStyle();

// Actual active preset for this session (1..6), or 0 if disabled.
[[nodiscard]] int EffectiveStyle();

[[nodiscard]] bool Active();

[[nodiscard]] QString Name(int styleId);
[[nodiscard]] QString Description(int styleId);

void SetStyle(int styleId);
void Reload();
void ClearCaches();

// Renders a crisp preview image off the UI thread (cached by style/size/accent/dark).
// Returns immediately if already cached; otherwise returns null and invokes onReady on main thread.
[[nodiscard]] QImage Preview(
	int styleId,
	const QSize &size,
	const QColor &accent,
	bool dark,
	Fn<void()> onReady);

// Opens the compact picker modal for choosing one of the 6 Studio wallpapers, Random, or Off.
void ShowPickerBox(
	Window::SessionController *controller,
	Fn<void()> onPicked = nullptr);

// Paints the current Studio wallpaper slice mapped into widget coordinates.
// Returns false if disabled (style == 0) so callers fall back to classic background.
bool Paint(
	QPainter &p,
	const QWidget *widget,
	const QRect &rect,
	bool blurred = false);

} // namespace Maw::StudioBg
