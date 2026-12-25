#include "extera/maw_studio_bg.h"

#include "base/event_filter.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "crl/crl_time.h"
#include "extera/extera_config.h"
#include "extera/maw_glass.h"
#include "extera/maw_video_bg.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "window/themes/window_theme.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtGui/QLinearGradient>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtGui/QSurfaceFormat>
#include <QtOpenGL/QOpenGLFramebufferObject>
#include <QtOpenGL/QOpenGLShaderProgram>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace Maw::StudioBg {
namespace {

constexpr float kPi = 3.14159265359f;
constexpr float kTau = 6.28318530718f;
constexpr float kLoopSeconds = 18.0f;

struct PresetInfo {
	const char *name;
	const char *desc;
};

constexpr std::array<PresetInfo, kCount> kPresets = {{
	{ "Веерные ленты",      "Sculpted Fan Ribbons" },
	{ "Шёлковые нити",      "Brushed Optical Silk" },
	{ "Жидкий титан",       "Liquid Titanium Folds" },
	{ "Стекло и каустики",  "Crystal Lens Caustics" },
	{ "Бархатный рельеф",   "Velvet Glass Contours" },
	{ "Хроматический шёлк", "Ethereal Chromatic Silk" },
}};

struct Vec2 {
	float x = 0.f;
	float y = 0.f;
};

struct Vec3 {
	float x = 0.f;
	float y = 0.f;
	float z = 0.f;
};

[[nodiscard]] inline Vec3 operator+(Vec3 a, Vec3 b) {
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

[[nodiscard]] inline Vec3 operator*(Vec3 a, float s) {
	return { a.x * s, a.y * s, a.z * s };
}

[[nodiscard]] inline Vec3 operator*(Vec3 a, Vec3 b) {
	return { a.x * b.x, a.y * b.y, a.z * b.z };
}

[[nodiscard]] inline float Dot(Vec3 a, Vec3 b) {
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] inline Vec3 Mix(Vec3 a, Vec3 b, float t) {
	t = std::clamp(t, 0.f, 1.f);
	return {
		a.x + (b.x - a.x) * t,
		a.y + (b.y - a.y) * t,
		a.z + (b.z - a.z) * t,
	};
}

[[nodiscard]] inline Vec3 Normalize(Vec3 v) {
	const auto l2 = v.x * v.x + v.y * v.y + v.z * v.z;
	if (l2 <= 1e-8f) {
		return { 0.f, 0.f, 1.f };
	}
	const auto inv = 1.f / std::sqrt(l2);
	return { v.x * inv, v.y * inv, v.z * inv };
}

[[nodiscard]] inline float Clamp01(float v) {
	return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

[[nodiscard]] inline float Smoothstep(float e0, float e1, float x) {
	const auto t = Clamp01((x - e0) / (e1 - e0));
	return t * t * (3.f - 2.f * t);
}

[[nodiscard]] inline float Frac(float x) {
	return x - std::floor(x);
}

[[nodiscard]] Vec3 RgbToHsl(Vec3 c) {
	const auto mx = std::max({ c.x, c.y, c.z });
	const auto mn = std::min({ c.x, c.y, c.z });
	float h = 0.f;
	float s = 0.f;
	const auto l = 0.5f * (mx + mn);
	const auto d = mx - mn;
	if (d > 1e-5f) {
		s = (l > 0.5f) ? (d / (2.f - mx - mn)) : (d / (mx + mn));
		if (mx == c.x) {
			h = (c.y - c.z) / d + (c.y < c.z ? 6.f : 0.f);
		} else if (mx == c.y) {
			h = (c.z - c.x) / d + 2.f;
		} else {
			h = (c.x - c.y) / d + 4.f;
		}
		h /= 6.f;
	}
	return { h, s, l };
}

[[nodiscard]] float HueToRgb(float p, float q, float t) {
	t = Frac(t);
	if (t < 1.f / 6.f) return p + (q - p) * 6.f * t;
	if (t < 0.5f) return q;
	if (t < 2.f / 3.f) return p + (q - p) * (2.f / 3.f - t) * 6.f;
	return p;
}

[[nodiscard]] Vec3 HslToRgb(float h, float s, float l) {
	s = Clamp01(s);
	l = Clamp01(l);
	if (s < 1e-5f) {
		return { l, l, l };
	}
	const auto q = (l < 0.5f) ? (l * (1.f + s)) : (l + s - l * s);
	const auto p = 2.f * l - q;
	return {
		HueToRgb(p, q, h + 1.f / 3.f),
		HueToRgb(p, q, h),
		HueToRgb(p, q, h - 1.f / 3.f),
	};
}

struct StudioPalette {
	Vec3 voidCol;
	Vec3 deepCol;
	Vec3 midCol;
	Vec3 brightCol;
	Vec3 specCol;
	Vec3 altCol;
};

[[nodiscard]] StudioPalette MakePalette(const QColor &accent, bool dark) {
	const auto hsl = RgbToHsl({
		float(accent.redF()),
		float(accent.greenF()),
		float(accent.blueF()),
	});
	const auto h = hsl.x;
	const auto s = hsl.y;
	// Preserve muted accents (e.g. #A6979C) while giving studio tonal richness
	const auto sRich = s * 0.85f
		+ (std::min(s * 1.10f, 0.84f) - s * 0.85f) * Smoothstep(0.08f, 0.45f, s);

	StudioPalette pal;
	if (dark) {
		pal.voidCol   = HslToRgb(h, sRich * 0.45f, 0.022f);
		pal.deepCol   = HslToRgb(h, sRich * 0.68f, 0.095f);
		pal.midCol    = HslToRgb(h, sRich * 0.80f, 0.34f);
		pal.brightCol = HslToRgb(Frac(h + 0.02f), sRich * 0.64f, 0.77f);
		pal.specCol   = HslToRgb(h, sRich * 0.24f, 0.96f);
		pal.altCol    = HslToRgb(Frac(h - 0.08f), sRich * 0.74f, 0.46f);
	} else {
		pal.voidCol   = HslToRgb(h, sRich * 0.22f, 0.94f);
		pal.deepCol   = HslToRgb(h, sRich * 0.42f, 0.81f);
		pal.midCol    = HslToRgb(h, sRich * 0.64f, 0.56f);
		pal.brightCol = HslToRgb(Frac(h + 0.02f), sRich * 0.58f, 0.32f);
		pal.specCol   = HslToRgb(h, sRich * 0.14f, 0.99f);
		pal.altCol    = HslToRgb(Frac(h - 0.08f), sRich * 0.60f, 0.66f);
	}
	return pal;
}

[[nodiscard]] inline float AcesChannel(float x) {
	return Clamp01((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

[[nodiscard]] inline uint32_t PackColor(Vec3 col, int x, int y, bool dark) {
	if (dark) {
		col.x = AcesChannel(col.x * 1.16f);
		col.y = AcesChannel(col.y * 1.16f);
		col.z = AcesChannel(col.z * 1.16f);
	} else {
		const auto ax = AcesChannel(col.x * 1.10f);
		const auto ay = AcesChannel(col.y * 1.10f);
		const auto az = AcesChannel(col.z * 1.10f);
		col.x = Clamp01(col.x + (ax - col.x) * 0.35f);
		col.y = Clamp01(col.y + (ay - col.y) * 0.35f);
		col.z = Clamp01(col.z + (az - col.z) * 0.35f);
	}
	// Very subtle anti-banding hash dither
	const auto h = uint32_t(x * 374761393u + y * 668265263u) ^ 0x5bd1e995u;
	const auto d = (float((h ^ (h >> 13)) & 255u) / 255.f - 0.5f) / 255.f;
	const auto r = uint32_t(Clamp01(col.x + d) * 255.f + 0.5f);
	const auto g = uint32_t(Clamp01(col.y + d) * 255.f + 0.5f);
	const auto b = uint32_t(Clamp01(col.z + d) * 255.f + 0.5f);
	return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// ---------------------------------------------------------------------------
// 01: Sculpted Fan Ribbons (with fast angular bbox rejection)
// ---------------------------------------------------------------------------
void RenderFanRibbons(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;

	const auto L1 = Normalize({ -0.48f, 0.62f, 0.65f });
	const auto L2 = Normalize({ 0.70f, -0.25f, 0.55f });
	const auto H1 = Normalize({ L1.x, L1.y, L1.z + 1.f });
	const auto H2 = Normalize({ L2.x, L2.y, L2.z + 1.f });

	constexpr int N = 14;
	std::array<float, N> baseAng{};
	std::array<float, N> breathe{};
	for (auto i = 0; i < N; ++i) {
		const auto iNorm = float(i) / float(N - 1);
		baseAng[i] = -0.14f + (1.62f + 0.14f) * iNorm;
		breathe[i] = 0.032f * std::sin(ph + iNorm * kTau);
	}
	const auto shadowMul = dark ? 0.10f : 0.68f;
	const auto rimStrength = dark ? 0.82f : 0.48f;

	for (auto py = 0; py < h; ++py) {
		// Match WebGL Y-up coordinates
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = (uvY - 0.5f);
		const auto dy = pY - (-0.62f);
		const auto dvY = uvY - 0.5f;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect;
			const auto dx = pX - 0.88f;
			const auto r = std::sqrt(dx * dx + dy * dy);
			const auto ang = std::atan2(dy, -dx);
			const auto smoothR = Smoothstep(0.06f, 0.55f, r);
			const auto edgeAA = 0.018f + 0.016f / std::max(r, 0.25f);
			const auto pivotGlow = 0.65f + (1.06f - 0.65f) * Smoothstep(0.05f, 0.48f, r);

			auto col = pal.voidCol;

			for (auto i = 0; i < N; ++i) {
				// Fast reject: blade never deviates more than ~0.27 rad from baseAng + breathe
				if (std::fabs(ang - (baseAng[i] + breathe[i])) > 0.27f) {
					continue;
				}
				const auto fi = float(i);
				const auto iNorm = fi / float(N - 1);
				const auto wv = 0.105f * std::sin(r * 4.4f - ph + iNorm * 5.2f)
					+ 0.048f * std::sin(r * 8.2f + ph - iNorm * 8.6f)
					+ 0.022f * std::cos(r * 2.4f - ph * 2.0f + iNorm * 3.0f);
				const auto bladeAng = baseAng[i] + breathe[i] + wv * smoothR;
				const auto halfW = 0.038f
					+ (0.062f - 0.038f) * (0.5f + 0.5f * std::sin(r * 3.4f - ph + iNorm * 4.0f));
				const auto d = (ang - bladeAng) / std::max(halfW, 0.015f);

				if (d < -1.45f || d > 1.15f) {
					continue;
				}

				const auto shadow = std::exp(-std::max(d + 0.88f, 0.f) * 3.8f)
					* Smoothstep(-1.40f, -0.55f, d);
				const auto shK = 1.f + (shadowMul - 1.f) * (shadow * 0.94f);
				col = col * shK;

				const auto inside = Smoothstep(-1.f - edgeAA, -1.f + edgeAA, d)
					* (1.f - Smoothstep(1.f - edgeAA, 1.f + edgeAA, d));
				if (inside > 0.002f) {
					const auto u = std::clamp(d, -1.f, 1.f);
					const auto nz = std::sqrt(std::max(0.02f, 1.f - u * u));
					const auto ridge = 0.5f + 0.5f * std::sin(r * 5.2f - ph + fi * 1.7f);
					const auto Nrm = Normalize({ u * 0.88f, -0.25f + wv * 2.4f, nz });

					const auto diff1 = std::max(Dot(Nrm, L1), 0.f);
					const auto diff2 = std::max(Dot(Nrm, L2), 0.f);
					const auto spec1 = std::pow(std::max(Dot(H1, Nrm), 0.f), 48.f);
					const auto spec2 = std::pow(std::max(Dot(H2, Nrm), 0.f), 26.f);
					const auto fres = std::pow(1.f - std::max(Nrm.z, 0.f), 3.6f);

					auto base = Mix(pal.deepCol, pal.midCol, Smoothstep(-0.82f, 0.42f, u));
					base = Mix(base, pal.brightCol, Smoothstep(-0.10f, 0.82f, diff1) * (0.65f + 0.35f * ridge));

					const auto ao = 0.20f + 0.80f * Smoothstep(-1.02f, -0.35f, u);
					auto lit = base * ((0.18f + 1.02f * diff1) * ao);
					lit = lit + pal.altCol * (diff2 * 0.24f);
					lit = lit + pal.specCol * (spec1 * 0.92f + spec2 * 0.26f + fres * 0.36f);

					const auto rimArg = (u - 0.90f) * 28.f;
					const auto rimLine = std::exp(-rimArg * rimArg);
					lit = lit + pal.specCol * (rimLine * rimStrength);
					lit = lit * pivotGlow;

					col = Mix(col, lit, inside);
				}
			}

			const auto dvX = uvX - 0.5f;
			const auto vig = 1.f - 0.30f * (dvX * dvX + dvY * dvY);
			const auto vigK = 1.f + (vig - 1.f) * (dark ? 0.85f : 0.25f);
			row[px] = PackColor(col * vigK, px, py, dark);
		}
	}
}

// ---------------------------------------------------------------------------
// 02: Brushed Optical Silk (Zoomed out * 1.48)
// ---------------------------------------------------------------------------
[[nodiscard]] inline float SilkHeight(float x, float y, float ph) {
	const auto s = x * 0.62f + y * 0.78f;
	const auto t = -x * 0.78f + y * 0.62f;
	const auto w1 = std::sin(t * 3.1f + 0.85f * std::sin(s * 1.9f + ph) + 0.35f * std::cos(s * 3.1f - ph));
	const auto w2 = std::sin(t * 5.8f - 0.65f * std::cos(s * 2.4f - ph) + 1.2f);
	const auto swell = std::cos(s * 1.4f - ph) * 0.35f;
	return w1 * 0.62f + w2 * 0.28f + swell * 0.22f;
}

void RenderOpticalSilk(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;
	constexpr auto kScale = 1.48f;
	constexpr auto kEps = 0.003f;
	const auto L1 = Normalize({ 0.42f, 0.58f, 0.70f });
	const auto L2 = Normalize({ -0.62f, -0.30f, 0.68f });
	const auto H1 = Normalize({ L1.x, L1.y, L1.z + 1.f });
	const auto H2 = Normalize({ L2.x, L2.y, L2.z + 1.f });
	const auto bgVoid = pal.voidCol * (dark ? 0.45f : 1.0f);

	for (auto py = 0; py < h; ++py) {
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = (uvY - 0.5f) * kScale;
		const auto dvY = uvY - 0.5f;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect * kScale;

			const auto s = pX * 0.64f + pY * 0.77f;
			const auto t = -pX * 0.77f + pY * 0.64f;
			const auto warp = 0.28f * std::sin(s * 2.2f - ph)
				+ 0.14f * std::cos(s * 3.9f + ph)
				+ 0.07f * std::sin(s * 6.0f - ph * 2.0f);
			const auto flowT = t + warp;

			const auto h0 = SilkHeight(pX, pY, ph);
			const auto hx = SilkHeight(pX + kEps, pY, ph);
			const auto hy = SilkHeight(pX, pY + kEps, ph);
			const auto Nrm = Normalize({ (h0 - hx) / kEps * 0.42f, (h0 - hy) / kEps * 0.42f, 1.f });

			const auto f1a = (flowT + 0.28f) * 5.2f;
			const auto f2a = (flowT - 0.05f) * 4.0f;
			const auto f3a = (flowT - 0.42f) * 5.8f;
			const auto foldEnv = std::clamp(
				std::exp(-f1a * f1a) * 0.88f
					+ std::exp(-f2a * f2a) * 1.04f
					+ std::exp(-f3a * f3a) * 0.78f,
				0.f,
				1.2f);

			const auto sc = flowT * 108.f + 4.5f * std::sin(s * 2.6f - ph);
			const auto m1 = std::pow(0.5f + 0.5f * std::sin(sc), 2.8f);
			const auto m2 = std::pow(0.5f + 0.5f * std::sin(sc * 1.618f + 2.1f * std::cos(s * 3.2f + ph)), 3.2f);
			const auto m3 = std::pow(0.5f + 0.5f * std::sin(sc * 2.41f + 1.4f * std::sin(s * 1.8f - ph)), 4.0f);
			const auto filament = Clamp01(m1 * 0.55f + m2 * 0.35f + m3 * 0.22f);

			const auto diff1 = std::max(Dot(Nrm, L1), 0.f);
			const auto spec1 = std::pow(std::max(Dot(H1, Nrm), 0.f), 34.f);
			const auto spec2 = std::pow(std::max(Dot(H2, Nrm), 0.f), 18.f);
			const auto shimmer = 0.66f + 0.34f * std::sin(s * 2.6f - ph + flowT * 3.f);

			auto silkBase = Mix(pal.deepCol, pal.midCol, 0.32f + 0.68f * diff1);
			silkBase = Mix(silkBase, pal.altCol, 0.28f * Smoothstep(-0.5f, 0.6f, s));

			const auto lightMask = foldEnv * (0.20f + 0.80f * filament) * shimmer;
			auto col = Mix(bgVoid, silkBase, Clamp01(foldEnv * 0.72f));
			col = col + pal.brightCol * (lightMask * (0.48f + 0.72f * spec1));
			col = col + pal.specCol * (std::pow(filament, 2.4f) * foldEnv * (0.42f + 0.85f * spec1) * shimmer);
			col = col + pal.altCol * (spec2 * foldEnv * 0.24f);

			const auto valley = Smoothstep(-0.32f, 0.42f, h0);
			col = col * ((dark ? 0.30f : 0.84f) + (1.08f - (dark ? 0.30f : 0.84f)) * valley);

			const auto dvX = uvX - 0.5f;
			const auto vig = 1.f - 0.32f * (dvX * dvX + dvY * dvY);
			const auto vigK = 1.f + (vig - 1.f) * (dark ? 0.88f : 0.20f);
			row[px] = PackColor(col * vigK, px, py, dark);
		}
	}
}

// ---------------------------------------------------------------------------
// 03: Liquid Titanium Folds (Zoomed out * 1.55)
// ---------------------------------------------------------------------------
[[nodiscard]] inline float MetalField(
		float px,
		float py,
		float ph,
		float c1x,
		float c1y,
		float c2x,
		float c2y) {
	auto qx = px + 0.28f * std::sin(py * 2.3f + c1x * 1.4f);
	auto qy = py + 0.28f * std::cos(px * 2.1f + c1y * 1.4f);
	qx += 0.14f * std::cos(qy * 3.8f - c2y * 1.2f);
	qy += 0.14f * std::sin(qx * 3.5f + c2x * 1.2f);
	const auto qLen = std::sqrt(qx * qx + qy * qy) * 2.6f;
	return std::sin(qx * 2.8f + qy * 2.0f + c1x) * 0.52f
		+ std::cos(qx * 4.4f - qy * 3.1f + c1y * 1.3f) * 0.28f
		+ std::sin(qLen - ph) * 0.22f;
}

void RenderLiquidTitanium(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;
	constexpr auto kScale = 1.55f;
	constexpr auto kEps = 0.0025f;

	const auto c1x = std::cos(ph);
	const auto c1y = std::sin(ph);
	const auto c2x = std::cos(ph * 2.f + 1.1f);
	const auto c2y = std::sin(ph * 2.f + 1.1f);
	const auto sb1Dir = Normalize({ -0.45f, 0.65f, 0.60f });
	const auto sb2Dir = Normalize({ 0.72f, -0.35f, 0.55f });
	const auto troughLo = dark ? 0.28f : 0.82f;

	for (auto py = 0; py < h; ++py) {
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = (uvY - 0.5f) * kScale;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect * kScale;

			const auto h0 = MetalField(pX, pY, ph, c1x, c1y, c2x, c2y);
			const auto hx = MetalField(pX + kEps, pY, ph, c1x, c1y, c2x, c2y);
			const auto hy = MetalField(pX, pY + kEps, ph, c1x, c1y, c2x, c2y);
			const auto Nrm = Normalize({ (h0 - hx) / kEps * 0.46f, (h0 - hy) / kEps * 0.46f, 1.f });

			// R = reflect(-V, Nrm) with V = (0,0,1)
			const auto rz = 2.f * Nrm.z * Nrm.z - 1.f;
			const Vec3 R = { 2.f * Nrm.z * Nrm.x, 2.f * Nrm.z * Nrm.y, rz };

			const auto sb1 = Smoothstep(0.62f, 0.89f, Dot(R, sb1Dir));
			const auto sb2 = Smoothstep(0.68f, 0.94f, Dot(R, sb2Dir));
			const auto hArg = (R.y - 0.12f * std::sin(R.x * 2.5f + ph)) * 14.f;
			const auto horizon = std::exp(-hArg * hArg);
			const auto fres = std::pow(1.f - std::max(Nrm.z, 0.f), 3.6f);

			auto col = Mix(pal.voidCol, pal.deepCol, Smoothstep(-0.85f, 0.85f, h0));
			col = Mix(col, pal.midCol, Smoothstep(-0.15f, 0.80f, Nrm.y * 0.6f + 0.5f) * 0.72f);
			col = col + pal.brightCol * (sb1 * 0.88f);
			col = col + pal.specCol * (std::pow(sb1, 3.8f) * 0.92f);
			col = col + pal.altCol * (sb2 * 0.64f);
			col = col + pal.specCol * (horizon * 0.72f);
			col = col + pal.brightCol * (fres * 0.58f);

			const auto trough = Smoothstep(-0.82f, -0.02f, R.y);
			row[px] = PackColor(col * (troughLo + (1.08f - troughLo) * trough), px, py, dark);
		}
	}
}

// ---------------------------------------------------------------------------
// 04: Crystal Lens Caustics
// ---------------------------------------------------------------------------
struct CausticRot {
	float c = 1.f;
	float s = 0.f;
};

[[nodiscard]] inline float CausticLayer(
		float px,
		float py,
		float ph,
		float scale,
		const std::array<CausticRot, 4> &rots) {
	auto qx = px * scale;
	auto qy = py * scale;
	float v = 0.f;
	for (auto i = 0; i < 4; ++i) {
		const auto fi = float(i);
		const auto rx = rots[i].c * qx - rots[i].s * qy;
		const auto ry = rots[i].s * qx + rots[i].c * qy;
		const auto wv = std::sin(rx * 2.1f + std::sin(ry * 1.7f + ph + fi * 1.4f))
			+ std::cos(ry * 2.3f - std::cos(rx * 1.6f - ph + fi * 1.9f));
		v += std::exp(-std::fabs(wv) * 6.8f);
		qx = rx * 1.18f + 0.35f;
		qy = ry * 1.18f - 0.22f;
	}
	return v * 0.42f;
}

void RenderCrystalCaustics(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;

	std::array<CausticRot, 4> rots{};
	for (auto i = 0; i < 4; ++i) {
		const auto a = float(i) * 1.5707f + 0.45f;
		rots[i] = { std::cos(a), std::sin(a) };
	}

	for (auto py = 0; py < h; ++py) {
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = uvY - 0.5f;
		const auto dvY = uvY - 0.5f;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect;
			const auto r2 = pX * pX + pY * pY;
			const auto lens = 1.f + 0.22f * r2;
			const auto lpX = pX * lens;
			const auto lpY = pY * lens;

			const auto pLen = std::sqrt(r2 + 1e-8f);
			const auto dMag = 0.005f + 0.009f * r2;
			const auto dx = (pX / pLen) * dMag;
			const auto dy = (pY / pLen) * dMag;

			const auto cR = CausticLayer(lpX + dx, lpY + dy, ph, 1.62f, rots);
			const auto cG = CausticLayer(lpX, lpY, ph, 1.62f, rots);
			const auto cB = CausticLayer(lpX - dx, lpY - dy, ph, 1.62f, rots);
			const auto pool = CausticLayer(lpX * 0.72f + 0.15f, lpY * 0.72f - 0.10f, ph, 1.1f, rots);

			auto col = Mix(pal.voidCol, pal.deepCol, 0.28f + 0.52f * Clamp01(pool * 0.75f));
			const auto tinted = Mix(pal.midCol, pal.brightCol, Clamp01(cG));

			if (dark) {
				col = col + Vec3{ tinted.x * cR, tinted.y * cG, tinted.z * cB } * 0.92f;
				col = col + pal.specCol * (std::pow(std::max(cG, 0.f), 2.1f) * 1.05f);
				col = col + pal.altCol * (std::max(cR - cB, 0.f) * 0.55f);
			} else {
				col = Mix(col, tinted, Clamp01(cG * 0.62f) * 0.70f);
				col = col + pal.specCol * (std::pow(std::max(cG, 0.f), 2.0f) * 0.52f);
			}

			const auto dvX = uvX - 0.5f;
			const auto vig = 1.f - 0.34f * (dvX * dvX + dvY * dvY);
			const auto vigK = 1.f + (vig - 1.f) * (dark ? 0.90f : 0.20f);
			row[px] = PackColor(col * vigK, px, py, dark);
		}
	}
}

// ---------------------------------------------------------------------------
// 05: Velvet Glass Contours (Zoomed out * 1.50)
// ---------------------------------------------------------------------------
[[nodiscard]] inline float TopoField(
		float px,
		float py,
		float ph,
		float o1x,
		float o1y,
		float o2x,
		float o2y) {
	const auto a1x = px - o1x + 0.22f;
	const auto a1y = py - o1y - 0.14f;
	const auto a2x = px - o2x - 0.28f;
	const auto a2y = py - o2y + 0.16f;
	const auto a3x = px + o1x * 0.8f - 0.05f;
	const auto a3y = py + o1y * 0.8f - 0.22f;
	return std::exp(-(a1x * a1x + a1y * a1y) * 2.3f) * 1.15f
		+ std::exp(-(a2x * a2x + a2y * a2y) * 2.0f) * 1.05f
		- std::exp(-(a3x * a3x + a3y * a3y) * 2.8f) * 0.65f
		+ 0.24f * std::sin(px * 2.6f + std::cos(py * 2.2f + ph))
			* std::cos(py * 2.1f - std::sin(px * 1.8f - ph));
}

void RenderVelvetContours(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;
	constexpr auto kScale = 1.50f;
	constexpr auto kEps = 0.0025f;
	constexpr auto kBands = 11.f;

	const auto o1x = std::cos(ph) * 0.32f;
	const auto o1y = std::sin(ph) * 0.24f;
	const auto o2x = std::sin(ph) * 0.28f;
	const auto o2y = -std::cos(ph) * 0.30f;
	const auto L = Normalize({ -0.5f, 0.65f, 0.7f });

	for (auto py = 0; py < h; ++py) {
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = (uvY - 0.5f) * kScale;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect * kScale;

			const auto f0 = TopoField(pX, pY, ph, o1x, o1y, o2x, o2y);
			const auto fx = TopoField(pX + kEps, pY, ph, o1x, o1y, o2x, o2y);
			const auto fy = TopoField(pX, pY + kEps, ph, o1x, o1y, o2x, o2y);
			const auto gx = (fx - f0) / kEps;
			const auto gy = (fy - f0) / kEps;
			const auto gradLen = std::max(std::sqrt(gx * gx + gy * gy), 0.08f);
			const auto Nrm = Normalize({ -gx * 0.48f, -gy * 0.48f, 1.f });

			const auto bandCoord = f0 * kBands;
			const auto bandId = std::floor(bandCoord);
			const auto bandFrac = bandCoord - bandId;

			const auto distToEdge = std::min(bandFrac, 1.f - bandFrac)
				/ (gradLen * kBands * 0.0046f + 0.012f);
			const auto contourLine = std::exp(-distToEdge * distToEdge * 4.5f);
			const auto terraceShade = Smoothstep(0.f, 0.14f, bandFrac)
				* (1.f - 0.28f * Smoothstep(0.82f, 1.f, bandFrac));

			const auto diff = std::max(Dot(Nrm, L), 0.f);
			const auto elevNorm = Clamp01((bandId / kBands) * 0.75f + 0.32f);

			auto col = Mix(pal.voidCol, pal.deepCol, elevNorm * 0.85f);
			col = Mix(col, pal.midCol, elevNorm * diff * 0.72f);
			col = col * (0.80f + 0.30f * terraceShade);

			if (dark) {
				const auto rimCol = Mix(pal.brightCol, pal.specCol, elevNorm);
				col = col + rimCol * (contourLine * (0.42f + 0.52f * elevNorm));
			} else {
				col = Mix(col, pal.specCol, contourLine * 0.58f);
			}
			row[px] = PackColor(col, px, py, dark);
		}
	}
}

// ---------------------------------------------------------------------------
// 06: Ethereal Chromatic Silk (Zoomed out * 1.22)
// ---------------------------------------------------------------------------
[[nodiscard]] inline Vec2 CurlWarp(float px, float py, float ph, float cx, float cy) {
	auto qx = px + 0.34f * std::sin(py * 2.2f + cx * 1.5f);
	auto qy = py + 0.34f * std::cos(px * 2.0f + cy * 1.5f);
	qx += 0.18f * std::cos(qy * 3.7f - cy * 1.8f);
	qy += 0.18f * std::sin(qx * 3.4f + cx * 1.8f);
	qx += 0.08f * std::sin(qy * 6.2f + qx * 2.5f + ph);
	qy += 0.08f * std::cos(qx * 5.8f - qy * 2.2f - ph);
	return { qx, qy };
}

void RenderChromaticSilk(
		QImage &img,
		const StudioPalette &pal,
		float ph,
		bool dark) {
	const auto w = img.width();
	const auto h = img.height();
	const auto invW = 1.f / float(std::max(1, w));
	const auto invH = 1.f / float(std::max(1, h));
	const auto aspect = float(w) * invH;
	constexpr auto kScale = 1.22f;

	const auto cx = std::cos(ph);
	const auto cy = std::sin(ph);
	const auto pocketLo = dark ? 0.28f : 0.84f;

	for (auto py = 0; py < h; ++py) {
		const auto uvY = 1.f - (float(py) + 0.5f) * invH;
		const auto pY = (uvY - 0.5f) * kScale;
		auto *row = reinterpret_cast<uint32_t*>(img.scanLine(py));

		for (auto px = 0; px < w; ++px) {
			const auto uvX = (float(px) + 0.5f) * invW;
			const auto pX = (uvX - 0.5f) * aspect * kScale;

			const auto w1 = CurlWarp(pX * 1.05f, pY * 1.05f, ph, cx, cy);
			const auto w2 = CurlWarp(pX * 1.35f + 0.4f, pY * 1.35f - 0.3f, -ph, cx, -cy);

			const auto v1 = 0.5f + 0.5f * std::sin(w1.x * 3.4f + w1.y * 2.6f);
			const auto v2 = 0.5f + 0.5f * std::cos(w2.x * 4.1f - w2.y * 3.2f);

			const auto crest1 = std::pow(std::sin(v1 * kPi), 7.f);
			const auto crest2 = std::pow(std::sin(v2 * kPi), 8.f);
			const auto ffArg = std::fabs(std::sin(w1.x * 5.2f + w2.y * 4.4f)) * 9.f;
			const auto fineFold = std::exp(-ffArg * ffArg);

			auto col = Mix(pal.voidCol, pal.deepCol, Smoothstep(0.18f, 0.82f, v1));
			col = Mix(col, pal.midCol, crest1 * 0.78f);
			col = Mix(col, pal.altCol, crest2 * 0.48f);
			col = col + pal.brightCol * (crest1 * crest2 * 1.05f + fineFold * 0.42f);
			col = col + pal.specCol * (std::pow(crest1 * fineFold, 1.6f) * (dark ? 1.05f : 0.48f));

			const auto pocket = Smoothstep(0.08f, 0.62f, v1 * 0.65f + v2 * 0.35f);
			row[px] = PackColor(col * (pocketLo + (1.10f - pocketLo) * pocket), px, py, dark);
		}
	}
}

[[nodiscard]] QImage RenderStyleImage(
		int styleId,
		const QSize &size,
		const QColor &accent,
		bool dark,
		float phase) {
	if (size.width() < 2 || size.height() < 2) {
		return QImage();
	}
	QImage img(size, QImage::Format_RGB32);
	const auto pal = MakePalette(accent, dark);
	switch (styleId) {
	case 1: RenderFanRibbons(img, pal, phase, dark); break;
	case 2: RenderOpticalSilk(img, pal, phase, dark); break;
	case 3: RenderLiquidTitanium(img, pal, phase, dark); break;
	case 4: RenderCrystalCaustics(img, pal, phase, dark); break;
	case 5: RenderVelvetContours(img, pal, phase, dark); break;
	case 6: RenderChromaticSilk(img, pal, phase, dark); break;
	default: return QImage();
	}
	return img;
}

[[nodiscard]] QImage MakeBlurredCopy(const QImage &src) {
	if (src.isNull()) {
		return QImage();
	}
	const auto smallSize = QSize(
		std::max(32, src.width() / 5),
		std::max(24, src.height() / 5));
	auto small = src.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::FastTransformation)
		.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	small = Images::Blur(std::move(small), true);
	small = Images::Blur(std::move(small), true);
	return small;
}

[[nodiscard]] int ConfiguredFps() {
	return std::clamp(Extera::Int(u"maw_studio_bg_fps"_q), 10, 120);
}

[[nodiscard]] int ConfiguredMaxEdge() {
	return std::clamp(Extera::Int(u"maw_studio_bg_res"_q), 480, 1920);
}

[[nodiscard]] QSize AdaptiveRenderSize(const QSize &windowSize, bool forGpu) {
	if (windowSize.isEmpty()) {
		return QSize();
	}
	const auto cfgEdge = ConfiguredMaxEdge();
	const auto lite = Extera::Bool(u"maw_opt_lite_glass"_q);
	const auto maxEdge = forGpu
		? (lite ? std::min(cfgEdge, 720) : cfgEdge)
		: std::max(cfgEdge, 960);
	const auto w = windowSize.width();
	const auto h = windowSize.height();
	const auto largest = std::max(w, h);
	if (largest <= maxEdge) {
		return QSize(std::max(64, w), std::max(48, h));
	}
	const auto scale = float(maxEdge) / float(largest);
	return QSize(
		std::max(64, int(std::round(w * scale))),
		std::max(48, int(std::round(h * scale))));
}

// ---------------------------------------------------------------------------
// Exact 6 Crisp GLSL Shaders (identical to HTML demo, Y-flipped for zero-copy glReadPixels)
// ---------------------------------------------------------------------------
constexpr const char *kVertBody = R"(
attribute vec2 a_pos;
void main() {
	gl_Position = vec4(a_pos, 0.0, 1.0);
}
)";

constexpr const char *kCommonFrag = R"(
uniform vec2 u_res;
uniform float u_phase;
uniform vec3 u_accent;
uniform float u_dark;

const float PI = 3.14159265359;
const float TAU = 6.28318530718;

vec2 localUv() {
	return vec2(gl_FragCoord.x / u_res.x, 1.0 - gl_FragCoord.y / u_res.y);
}

vec3 rgb2hsl(vec3 c) {
	float mx = max(max(c.r, c.g), c.b);
	float mn = min(min(c.r, c.g), c.b);
	float h = 0.0, s = 0.0, l = 0.5 * (mx + mn);
	float d = mx - mn;
	if (d > 1e-5) {
		s = l > 0.5 ? d / (2.0 - mx - mn) : d / (mx + mn);
		if (mx == c.r) h = (c.g - c.b) / d + (c.g < c.b ? 6.0 : 0.0);
		else if (mx == c.g) h = (c.b - c.r) / d + 2.0;
		else h = (c.r - c.g) / d + 4.0;
		h /= 6.0;
	}
	return vec3(h, s, l);
}

float hue2rgb(float p, float q, float t) {
	t = fract(t);
	if (t < 1.0/6.0) return p + (q - p) * 6.0 * t;
	if (t < 0.5) return q;
	if (t < 2.0/3.0) return p + (q - p) * (2.0/3.0 - t) * 6.0;
	return p;
}

vec3 hsl2rgb(vec3 hsl) {
	float h = hsl.x, s = clamp(hsl.y, 0.0, 1.0), l = clamp(hsl.z, 0.0, 1.0);
	if (s < 1e-5) return vec3(l);
	float q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
	float p = 2.0 * l - q;
	return vec3(hue2rgb(p, q, h + 1.0/3.0), hue2rgb(p, q, h), hue2rgb(p, q, h - 1.0/3.0));
}

struct StudioPalette {
	vec3 voidCol;
	vec3 deepCol;
	vec3 midCol;
	vec3 brightCol;
	vec3 specCol;
	vec3 altCol;
};

StudioPalette makePalette(vec3 acc, float darkMode) {
	vec3 hsl = rgb2hsl(acc);
	float h = hsl.x;
	float s = hsl.y;
	float sRich = mix(s * 0.85, min(s * 1.10, 0.84), smoothstep(0.08, 0.45, s));
	StudioPalette pal;
	if (darkMode > 0.5) {
		pal.voidCol   = hsl2rgb(vec3(h, sRich * 0.45, 0.022));
		pal.deepCol   = hsl2rgb(vec3(h, sRich * 0.68, 0.095));
		pal.midCol    = hsl2rgb(vec3(h, sRich * 0.80, 0.34));
		pal.brightCol = hsl2rgb(vec3(fract(h + 0.02), sRich * 0.64, 0.77));
		pal.specCol   = hsl2rgb(vec3(h, sRich * 0.24, 0.96));
		pal.altCol    = hsl2rgb(vec3(fract(h - 0.08), sRich * 0.74, 0.46));
	} else {
		pal.voidCol   = hsl2rgb(vec3(h, sRich * 0.22, 0.94));
		pal.deepCol   = hsl2rgb(vec3(h, sRich * 0.42, 0.81));
		pal.midCol    = hsl2rgb(vec3(h, sRich * 0.64, 0.56));
		pal.brightCol = hsl2rgb(vec3(fract(h + 0.02), sRich * 0.58, 0.32));
		pal.specCol   = hsl2rgb(vec3(h, sRich * 0.14, 0.99));
		pal.altCol    = hsl2rgb(vec3(fract(h - 0.08), sRich * 0.60, 0.66));
	}
	return pal;
}

vec3 aces(vec3 x) {
	const float a = 2.51;
	const float b = 0.03;
	const float c = 2.43;
	const float d = 0.59;
	const float e = 0.14;
	return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float hash12(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

vec3 finalizeColor(vec3 col, vec2 fragCoord, float darkMode) {
	if (darkMode > 0.5) {
		col = aces(col * 1.16);
	} else {
		col = mix(col, aces(col * 1.10), 0.35);
	}
	float dither = (hash12(fragCoord) - 0.5) / 255.0;
	vec3 c = clamp(col + dither, 0.0, 1.0);
#ifdef MAW_SWAP_RB
	return c.bgr;
#else
	return c;
#endif
}
)";

constexpr std::array<const char *, kCount> kFragBodies = {{
	// 01: Sculpted Fan Ribbons
	R"(
float ribbonEval(vec2 p, float iNorm, float ph, out float waveVal) {
	vec2 pivot = vec2(0.88, -0.62);
	vec2 d = p - pivot;
	float r = length(d);
	float ang = atan(d.y, -d.x);
	float baseAng = mix(-0.14, 1.62, iNorm);
	float breathe = 0.032 * sin(ph + iNorm * TAU);
	float wave = 0.105 * sin(r * 4.4 - ph + iNorm * 5.2)
	           + 0.048 * sin(r * 8.2 + ph - iNorm * 8.6)
	           + 0.022 * cos(r * 2.4 - ph * 2.0 + iNorm * 3.0);
	waveVal = wave;
	float bladeAng = baseAng + breathe + wave * smoothstep(0.06, 0.55, r);
	float halfW = mix(0.038, 0.062, 0.5 + 0.5 * sin(r * 3.4 - ph + iNorm * 4.0));
	return (ang - bladeAng) / max(halfW, 0.015);
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
	StudioPalette pal = makePalette(u_accent, u_dark);
	vec3 col = pal.voidCol;
	vec2 pivot = vec2(0.88, -0.62);
	float rGlobal = length(p - pivot);
	for (int i = 0; i < 14; i++) {
		float fi = float(i);
		float iNorm = fi / 13.0;
		float wv;
		float d = ribbonEval(p, iNorm, u_phase, wv);
		float shadow = exp(-max(d + 0.88, 0.0) * 3.8) * smoothstep(-1.40, -0.55, d);
		col *= mix(1.0, u_dark > 0.5 ? 0.10 : 0.68, shadow * 0.94);
		float edgeAA = 0.018 + 0.016 / max(rGlobal, 0.25);
		float inside = smoothstep(-1.0 - edgeAA, -1.0 + edgeAA, d) * (1.0 - smoothstep(1.0 - edgeAA, 1.0 + edgeAA, d));
		if (inside > 0.001) {
			float u = clamp(d, -1.0, 1.0);
			float nz = sqrt(max(0.02, 1.0 - u * u));
			float ridge = 0.5 + 0.5 * sin(rGlobal * 5.2 - u_phase + fi * 1.7);
			vec3 Nrm = normalize(vec3(u * 0.88, -0.25 + wv * 2.4, nz));
			vec3 L1 = normalize(vec3(-0.48, 0.62, 0.65));
			vec3 L2 = normalize(vec3(0.70, -0.25, 0.55));
			vec3 V = vec3(0.0, 0.0, 1.0);
			float diff1 = max(dot(Nrm, L1), 0.0);
			float diff2 = max(dot(Nrm, L2), 0.0);
			float spec1 = pow(max(dot(normalize(L1 + V), Nrm), 0.0), 48.0);
			float spec2 = pow(max(dot(normalize(L2 + V), Nrm), 0.0), 26.0);
			float fres = pow(1.0 - max(dot(Nrm, V), 0.0), 3.6);
			vec3 base = mix(pal.deepCol, pal.midCol, smoothstep(-0.82, 0.42, u));
			base = mix(base, pal.brightCol, smoothstep(-0.10, 0.82, diff1) * (0.65 + 0.35 * ridge));
			float ao = smoothstep(-1.02, -0.35, u);
			vec3 lit = base * (0.18 + 1.02 * diff1) * mix(0.20, 1.0, ao);
			lit += pal.altCol * diff2 * 0.24;
			lit += pal.specCol * (spec1 * 0.92 + spec2 * 0.26 + fres * 0.36);
			float rimLine = exp(-pow((u - 0.90) * 28.0, 2.0));
			lit += pal.specCol * rimLine * (u_dark > 0.5 ? 0.82 : 0.48);
			lit *= mix(0.65, 1.06, smoothstep(0.05, 0.48, rGlobal));
			col = mix(col, lit, inside);
		}
	}
	float vig = 1.0 - 0.30 * dot(uv - 0.5, uv - 0.5);
	col *= mix(1.0, vig, u_dark > 0.5 ? 0.85 : 0.25);
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
	// 02: Brushed Optical Silk
	R"(
float silkHeight(vec2 p, float ph) {
	float s = p.x * 0.62 + p.y * 0.78;
	float t = -p.x * 0.78 + p.y * 0.62;
	float wave1 = sin(t * 3.1 + 0.85 * sin(s * 1.9 + ph) + 0.35 * cos(s * 3.1 - ph));
	float wave2 = sin(t * 5.8 - 0.65 * cos(s * 2.4 - ph) + 1.2);
	float swell = cos(s * 1.4 - ph) * 0.35;
	return wave1 * 0.62 + wave2 * 0.28 + swell * 0.22;
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0) * 1.48;
	StudioPalette pal = makePalette(u_accent, u_dark);
	float s = p.x * 0.64 + p.y * 0.77;
	float t = -p.x * 0.77 + p.y * 0.64;
	float warp = 0.28 * sin(s * 2.2 - u_phase)
	           + 0.14 * cos(s * 3.9 + u_phase)
	           + 0.07 * sin(s * 6.0 - u_phase * 2.0);
	float flowT = t + warp;
	float eps = 0.003;
	float h0 = silkHeight(p, u_phase);
	float hx = silkHeight(p + vec2(eps, 0.0), u_phase);
	float hy = silkHeight(p + vec2(0.0, eps), u_phase);
	vec3 Nrm = normalize(vec3((h0 - hx) / eps * 0.42, (h0 - hy) / eps * 0.42, 1.0));
	float fold1 = exp(-pow((flowT + 0.28) * 5.2, 2.0));
	float fold2 = exp(-pow((flowT - 0.05) * 4.0, 2.0));
	float fold3 = exp(-pow((flowT - 0.42) * 5.8, 2.0));
	float foldEnvelope = clamp(fold1 * 0.88 + fold2 * 1.04 + fold3 * 0.78, 0.0, 1.2);
	float strandCoord = flowT * 108.0 + 4.5 * sin(s * 2.6 - u_phase);
	float m1 = pow(0.5 + 0.5 * sin(strandCoord), 2.8);
	float m2 = pow(0.5 + 0.5 * sin(strandCoord * 1.618 + 2.1 * cos(s * 3.2 + u_phase)), 3.2);
	float m3 = pow(0.5 + 0.5 * sin(strandCoord * 2.41 + 1.4 * sin(s * 1.8 - u_phase)), 4.0);
	float filament = clamp(m1 * 0.55 + m2 * 0.35 + m3 * 0.22, 0.0, 1.0);
	vec3 L1 = normalize(vec3(0.42, 0.58, 0.70));
	vec3 L2 = normalize(vec3(-0.62, -0.30, 0.68));
	vec3 V = vec3(0.0, 0.0, 1.0);
	float diff1 = max(dot(Nrm, L1), 0.0);
	float spec1 = pow(max(dot(normalize(L1 + V), Nrm), 0.0), 34.0);
	float spec2 = pow(max(dot(normalize(L2 + V), Nrm), 0.0), 18.0);
	float shimmer = 0.66 + 0.34 * sin(s * 2.6 - u_phase + flowT * 3.0);
	vec3 col = pal.voidCol * (u_dark > 0.5 ? 0.45 : 1.0);
	vec3 silkBase = mix(pal.deepCol, pal.midCol, 0.32 + 0.68 * diff1);
	silkBase = mix(silkBase, pal.altCol, 0.28 * smoothstep(-0.5, 0.6, s));
	float lightMask = foldEnvelope * (0.20 + 0.80 * filament) * shimmer;
	col = mix(col, silkBase, clamp(foldEnvelope * 0.72, 0.0, 1.0));
	col += pal.brightCol * lightMask * (0.48 + 0.72 * spec1);
	col += pal.specCol * pow(filament, 2.4) * foldEnvelope * (0.42 + 0.85 * spec1) * shimmer;
	col += pal.altCol * spec2 * foldEnvelope * 0.24;
	float valley = smoothstep(-0.32, 0.42, h0);
	col *= mix(u_dark > 0.5 ? 0.30 : 0.84, 1.08, valley);
	float vig = 1.0 - 0.32 * dot(uv - 0.5, uv - 0.5);
	col *= mix(1.0, vig, u_dark > 0.5 ? 0.88 : 0.2);
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
	// 03: Liquid Titanium Folds
	R"(
float metalField(vec2 p, float ph) {
	vec2 q = p;
	vec2 c1 = vec2(cos(ph), sin(ph));
	vec2 c2 = vec2(cos(ph * 2.0 + 1.1), sin(ph * 2.0 + 1.1));
	q += 0.28 * vec2(sin(p.y * 2.3 + c1.x * 1.4), cos(p.x * 2.1 + c1.y * 1.4));
	q += 0.14 * vec2(cos(q.y * 3.8 - c2.y * 1.2), sin(q.x * 3.5 + c2.x * 1.2));
	return sin(q.x * 2.8 + q.y * 2.0 + c1.x) * 0.52
	     + cos(q.x * 4.4 - q.y * 3.1 + c1.y * 1.3) * 0.28
	     + sin(length(q * 2.6) - ph) * 0.22;
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0) * 1.55;
	StudioPalette pal = makePalette(u_accent, u_dark);
	float e = 0.0025;
	float h0 = metalField(p, u_phase);
	float hx = metalField(p + vec2(e, 0.0), u_phase);
	float hy = metalField(p + vec2(0.0, e), u_phase);
	vec3 Nrm = normalize(vec3((h0 - hx) / e * 0.46, (h0 - hy) / e * 0.46, 1.0));
	vec3 V = vec3(0.0, 0.0, 1.0);
	vec3 R = reflect(-V, Nrm);
	float softbox1 = smoothstep(0.62, 0.89, dot(R, normalize(vec3(-0.45, 0.65, 0.60))));
	float softbox2 = smoothstep(0.68, 0.94, dot(R, normalize(vec3(0.72, -0.35, 0.55))));
	float horizonStrip = exp(-pow((R.y - 0.12 * sin(R.x * 2.5 + u_phase)) * 14.0, 2.0));
	float fres = pow(1.0 - max(dot(Nrm, V), 0.0), 3.6);
	vec3 col = mix(pal.voidCol, pal.deepCol, smoothstep(-0.85, 0.85, h0));
	col = mix(col, pal.midCol, smoothstep(-0.15, 0.80, Nrm.y * 0.6 + 0.5) * 0.72);
	col += pal.brightCol * softbox1 * 0.88;
	col += pal.specCol * pow(softbox1, 3.8) * 0.92;
	col += pal.altCol * softbox2 * 0.64;
	col += pal.specCol * horizonStrip * 0.72;
	col += pal.brightCol * fres * 0.58;
	float trough = smoothstep(-0.82, -0.02, R.y);
	col *= mix(u_dark > 0.5 ? 0.28 : 0.82, 1.08, trough);
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
	// 04: Crystal Lens Caustics
	R"(
float causticLayer(vec2 p, float ph, float scale) {
	vec2 q = p * scale;
	float v = 0.0;
	for (int i = 0; i < 4; i++) {
		float fi = float(i);
		float a = fi * 1.5707 + 0.45;
		mat2 m = mat2(cos(a), -sin(a), sin(a), cos(a));
		vec2 r = m * q;
		float w = sin(r.x * 2.1 + sin(r.y * 1.7 + ph + fi * 1.4))
		        + cos(r.y * 2.3 - cos(r.x * 1.6 - ph + fi * 1.9));
		v += exp(-abs(w) * 6.8);
		q = m * q * 1.18 + vec2(0.35, -0.22);
	}
	return v * 0.42;
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
	StudioPalette pal = makePalette(u_accent, u_dark);
	float r2 = dot(p, p);
	vec2 lp = p * (1.0 + 0.22 * r2);
	vec2 disp = normalize(p + vec2(1e-4)) * (0.005 + 0.009 * r2);
	float cR = causticLayer(lp + disp, u_phase, 1.62);
	float cG = causticLayer(lp,        u_phase, 1.62);
	float cB = causticLayer(lp - disp, u_phase, 1.62);
	float softPool = causticLayer(lp * 0.72 + vec2(0.15, -0.1), u_phase, 1.1);
	vec3 col = mix(pal.voidCol, pal.deepCol, 0.28 + 0.52 * clamp(softPool * 0.75, 0.0, 1.0));
	vec3 causticRGB = vec3(cR, cG, cB);
	vec3 tinted = mix(pal.midCol, pal.brightCol, clamp(cG, 0.0, 1.0));
	if (u_dark > 0.5) {
		col += tinted * causticRGB * 0.92;
		col += pal.specCol * pow(max(cG, 0.0), 2.1) * 1.05;
		col += pal.altCol * max(cR - cB, 0.0) * 0.55;
	} else {
		col = mix(col, tinted, clamp(cG * 0.62, 0.0, 0.70));
		col += pal.specCol * pow(max(cG, 0.0), 2.0) * 0.52;
	}
	float vig = 1.0 - 0.34 * dot(uv - 0.5, uv - 0.5);
	col *= mix(1.0, vig, u_dark > 0.5 ? 0.9 : 0.2);
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
	// 05: Velvet Glass Contours
	R"(
float topoField(vec2 p, float ph) {
	vec2 o1 = vec2(cos(ph) * 0.32, sin(ph) * 0.24);
	vec2 o2 = vec2(sin(ph) * 0.28, -cos(ph) * 0.30);
	float f = 0.0;
	f += exp(-dot(p - o1 - vec2(-0.22, 0.14), p - o1 - vec2(-0.22, 0.14)) * 2.3) * 1.15;
	f += exp(-dot(p - o2 - vec2(0.28, -0.16), p - o2 - vec2(0.28, -0.16)) * 2.0) * 1.05;
	f -= exp(-dot(p + o1 * 0.8 - vec2(0.05, 0.22), p + o1 * 0.8 - vec2(0.05, 0.22)) * 2.8) * 0.65;
	f += 0.24 * sin(p.x * 2.6 + cos(p.y * 2.2 + ph)) * cos(p.y * 2.1 - sin(p.x * 1.8 - ph));
	return f;
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0) * 1.50;
	StudioPalette pal = makePalette(u_accent, u_dark);
	float e = 0.0025;
	float h = topoField(p, u_phase);
	float hx = topoField(p + vec2(e, 0.0), u_phase);
	float hy = topoField(p + vec2(0.0, e), u_phase);
	vec2 grad = vec2(hx - h, hy - h) / e;
	float gradLen = max(length(grad), 0.08);
	vec3 Nrm = normalize(vec3(-grad * 0.48, 1.0));
	float bands = 11.0;
	float bandCoord = h * bands;
	float bandId = floor(bandCoord);
	float bandFrac = fract(bandCoord);
	float distToEdge = min(bandFrac, 1.0 - bandFrac) / (gradLen * bands * 0.0046 + 0.012);
	float contourLine = exp(-distToEdge * distToEdge * 4.5);
	float terraceShade = smoothstep(0.0, 0.14, bandFrac) * (1.0 - 0.28 * smoothstep(0.82, 1.0, bandFrac));
	vec3 L = normalize(vec3(-0.5, 0.65, 0.7));
	float diff = max(dot(Nrm, L), 0.0);
	float elevNorm = clamp((bandId / bands) * 0.75 + 0.32, 0.0, 1.0);
	vec3 col = mix(pal.voidCol, pal.deepCol, elevNorm * 0.85);
	col = mix(col, pal.midCol, elevNorm * diff * 0.72);
	col *= mix(0.80, 1.10, terraceShade);
	vec3 rimCol = mix(pal.brightCol, pal.specCol, elevNorm);
	if (u_dark > 0.5) {
		col += rimCol * contourLine * (0.42 + 0.52 * elevNorm);
	} else {
		col = mix(col, pal.specCol, contourLine * 0.58);
	}
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
	// 06: Ethereal Chromatic Silk
	R"(
vec2 curlWarp(vec2 p, float ph) {
	vec2 c = vec2(cos(ph), sin(ph));
	vec2 q = p;
	q += 0.34 * vec2(sin(p.y * 2.2 + c.x * 1.5), cos(p.x * 2.0 + c.y * 1.5));
	q += 0.18 * vec2(cos(q.y * 3.7 - c.y * 1.8), sin(q.x * 3.4 + c.x * 1.8));
	q += 0.08 * vec2(sin(q.y * 6.2 + q.x * 2.5 + ph), cos(q.x * 5.8 - q.y * 2.2 - ph));
	return q;
}
void main() {
	vec2 uv = localUv();
	float aspect = u_res.x / u_res.y;
	vec2 p = (uv - 0.5) * vec2(aspect, 1.0) * 1.22;
	StudioPalette pal = makePalette(u_accent, u_dark);
	vec2 w1 = curlWarp(p * 1.05, u_phase);
	vec2 w2 = curlWarp(p * 1.35 + vec2(0.4, -0.3), -u_phase);
	float v1 = 0.5 + 0.5 * sin(w1.x * 3.4 + w1.y * 2.6);
	float v2 = 0.5 + 0.5 * cos(w2.x * 4.1 - w2.y * 3.2);
	float crest1 = pow(sin(v1 * PI), 7.0);
	float crest2 = pow(sin(v2 * PI), 8.0);
	float fineFold = exp(-pow(abs(sin(w1.x * 5.2 + w2.y * 4.4)) * 9.0, 2.0));
	vec3 col = mix(pal.voidCol, pal.deepCol, smoothstep(0.18, 0.82, v1));
	col = mix(col, pal.midCol, crest1 * 0.78);
	col = mix(col, pal.altCol, crest2 * 0.48);
	col += pal.brightCol * (crest1 * crest2 * 1.05 + fineFold * 0.42);
	col += pal.specCol * pow(crest1 * fineFold, 1.6) * (u_dark > 0.5 ? 1.05 : 0.48);
	float pocket = smoothstep(0.08, 0.62, v1 * 0.65 + v2 * 0.35);
	col *= mix(u_dark > 0.5 ? 0.28 : 0.84, 1.10, pocket);
	gl_FragColor = vec4(finalizeColor(col, gl_FragCoord.xy, u_dark), 1.0);
}
)",
}};

struct TargetEntry {
	QPointer<const QWidget> widget;
	crl::time lastSeen = 0;
};

struct PreviewKey {
	int styleId = 0;
	int w = 0;
	int h = 0;
	QRgb accent = 0;
	bool dark = true;

	bool operator<(const PreviewKey &o) const {
		return std::tie(styleId, w, h, accent, dark)
			< std::tie(o.styleId, o.w, o.h, o.accent, o.dark);
	}
};

struct RuntimeState {
	int randomPick = 0;
	uint64 generation = 1;
	bool cpuInFlight = false;
	bool cpuDirty = false;
	bool cleanupRegistered = false;

	// Shared GPU worker state
	std::mutex mtx;
	std::condition_variable cv;
	std::thread gpuThread;
	std::unique_ptr<QOffscreenSurface> surface;
	bool gpuStarted = false;
	bool gpuFailed = false;
	bool gpuStop = false;
	bool gpuWantActive = false;
	bool gpuAppActive = true;
	bool gpuStatic = false;
	int gpuIntervalMs = 33;
	int gpuStyle = 0;
	QSize gpuTargetSize;
	QColor gpuAccent;
	bool gpuDark = true;
	uint64 gpuGen = 1;

	// Front-buffer images swapped atomically under mtx
	QImage frontCrisp;
	QImage frontBlurred;
	std::atomic<bool> repaintPending = false;
	std::atomic<crl::time> lastBlurredPaintAt = 0;

	QSize lastWindowSize;
	int lastStyle = 0;
	QColor lastAccent;
	bool lastDark = true;

	std::vector<TargetEntry> targets;
	std::map<PreviewKey, QImage> previews;
	std::map<PreviewKey, std::vector<Fn<void()>>> previewWaiters;

	~RuntimeState() {
		{
			std::lock_guard<std::mutex> lock(mtx);
			gpuStop = true;
			++gpuGen;
		}
		cv.notify_all();
		if (gpuThread.joinable()) {
			gpuThread.join();
		}
	}
};

RuntimeState &State();
void RepaintTargets();
void ScheduleCpuFallback();

void RunGpuLoop(RuntimeState *s) {
	QOpenGLContext ctx;
	ctx.setFormat(s->surface->format());
	if (!ctx.create() || !ctx.makeCurrent(s->surface.get())) {
		{
			std::lock_guard<std::mutex> lock(s->mtx);
			s->gpuFailed = true;
		}
		crl::on_main([] { ScheduleCpuFallback(); });
		return;
	}

	auto *gl = ctx.functions();
	const auto isGles = ctx.isOpenGLES();
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
	const auto nativeFormat = QImage::Format_RGB32;
	const QString rbMacro = u"#define MAW_SWAP_RB 1\n"_q;
#else
	const auto nativeFormat = QImage::Format_RGBA8888;
	const QString rbMacro;
#endif
	const QString header = (isGles
		? u"#version 100\nprecision highp float;\n"_q
		: u"#version 120\n"_q) + rbMacro;

	std::array<std::unique_ptr<QOpenGLShaderProgram>, kCount> programs;
	for (auto i = 0; i < kCount; ++i) {
		auto prog = std::make_unique<QOpenGLShaderProgram>();
		if (!prog->addShaderFromSourceCode(QOpenGLShader::Vertex, header + QLatin1String(kVertBody))
			|| !prog->addShaderFromSourceCode(
				QOpenGLShader::Fragment,
				header + QLatin1String(kCommonFrag) + QLatin1String(kFragBodies[i]))
			|| !prog->link()) {
			prog.reset();
		}
		programs[i] = std::move(prog);
	}

	static constexpr GLfloat kQuad[12] = {
		-1.f, -1.f,  1.f, -1.f, -1.f,  1.f,
		-1.f,  1.f,  1.f, -1.f,  1.f,  1.f,
	};

	std::unique_ptr<QOpenGLFramebufferObject> fbo;
	QImage backCrisp[2];
	int backIdx = 0;
	float phase = 0.f;
	auto lastTick = crl::now();
	uint64 renderedStaticGen = 0;

	while (true) {
		int styleId = 0;
		QSize targetSize;
		QColor accent;
		bool dark = true;
		bool isStatic = false;
		int intervalMs = 33;
		uint64 gen = 0;
		bool needBlurred = false;

		{
			std::unique_lock<std::mutex> lock(s->mtx);
			s->cv.wait(lock, [&] {
				if (s->gpuStop) return true;
				if (!s->gpuWantActive || s->gpuStyle < 1 || s->gpuStyle > kCount || s->gpuTargetSize.isEmpty()) {
					return false;
				}
				if (s->frontCrisp.isNull()) {
					return true;
				}
				if (s->gpuStatic && renderedStaticGen == s->gpuGen) {
					return false;
				}
				return s->gpuAppActive || renderedStaticGen != s->gpuGen;
			});
			if (s->gpuStop) {
				break;
			}
			styleId = s->gpuStyle;
			targetSize = s->gpuTargetSize;
			accent = s->gpuAccent;
			dark = s->gpuDark;
			isStatic = s->gpuStatic;
			intervalMs = s->gpuIntervalMs;
			gen = s->gpuGen;
			needBlurred = s->frontBlurred.isNull();
		}

		const auto &prog = programs[styleId - 1];
		if (!prog) {
			std::lock_guard<std::mutex> lock(s->mtx);
			s->gpuFailed = true;
			crl::on_main([] { ScheduleCpuFallback(); });
			break;
		}

		if (!fbo || fbo->size() != targetSize) {
			fbo = std::make_unique<QOpenGLFramebufferObject>(targetSize);
			if (!fbo->isValid()) {
				fbo.reset();
				std::lock_guard<std::mutex> lock(s->mtx);
				s->gpuFailed = true;
				crl::on_main([] { ScheduleCpuFallback(); });
				break;
			}
		}

		const auto now = crl::now();
		const auto dt = std::clamp(float(now - lastTick) / 1000.f, 0.f, 0.1f);
		lastTick = now;
		if (!isStatic) {
			phase = std::fmod(phase + (dt / kLoopSeconds) * kTau, kTau);
		}
		const auto drawPhase = isStatic ? ((styleId == 4) ? 0.6f : 0.35f) : phase;

		fbo->bind();
		gl->glViewport(0, 0, targetSize.width(), targetSize.height());
		prog->bind();
		const auto posLoc = prog->attributeLocation("a_pos");
		prog->enableAttributeArray(posLoc);
		prog->setAttributeArray(posLoc, GL_FLOAT, kQuad, 2);
		prog->setUniformValue("u_res", float(targetSize.width()), float(targetSize.height()));
		prog->setUniformValue("u_phase", drawPhase);
		prog->setUniformValue("u_accent", float(accent.redF()), float(accent.greenF()), float(accent.blueF()));
		prog->setUniformValue("u_dark", dark ? 1.0f : 0.0f);
		gl->glDrawArrays(GL_TRIANGLES, 0, 6);
		prog->disableAttributeArray(posLoc);
		prog->release();

		auto &buf = backCrisp[backIdx];
		backIdx ^= 1;
		if (buf.size() != targetSize
			|| buf.format() != nativeFormat
			|| !buf.isDetached()) {
			buf = QImage(targetSize, nativeFormat);
		}
		gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
		gl->glReadPixels(
			0,
			0,
			targetSize.width(),
			targetSize.height(),
			GL_RGBA,
			GL_UNSIGNED_BYTE,
			buf.bits());
		fbo->release();

		const auto blurStamp = s->lastBlurredPaintAt.load(std::memory_order_relaxed);
		const auto wantBlur = needBlurred || (blurStamp > 0 && (now - blurStamp) < crl::time(4000));
		auto blurred = wantBlur ? MakeBlurredCopy(buf) : QImage();

		{
			std::lock_guard<std::mutex> lock(s->mtx);
			if (s->gpuGen == gen) {
				s->frontCrisp = buf;
				if (!blurred.isNull()) {
					s->frontBlurred = std::move(blurred);
				}
				renderedStaticGen = gen;
			}
		}

		if (!s->repaintPending.exchange(true)) {
			crl::on_main([] {
				auto &st = State();
				st.repaintPending.store(false);
				RepaintTargets();
			});
		}

		if (!isStatic) {
			const auto elapsed = crl::now() - now;
			const auto sleepMs = std::max<int64_t>(8, int64_t(intervalMs) - elapsed);
			std::unique_lock<std::mutex> lock(s->mtx);
			s->cv.wait_for(lock, std::chrono::milliseconds(sleepMs), [&] {
				return s->gpuStop || s->gpuGen != gen;
			});
		}
	}

	fbo.reset();
	for (auto &p : programs) {
		p.reset();
	}
	ctx.doneCurrent();
}

RuntimeState &State() {
	static RuntimeState s;
	if (!s.cleanupRegistered) {
		s.cleanupRegistered = true;
		if (const auto app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
			QObject::connect(app, &QApplication::applicationStateChanged, [](Qt::ApplicationState state) {
				auto &st = State();
				const auto active = (state == Qt::ApplicationActive)
					|| !Extera::Bool(u"maw_opt_pause_bg"_q);
				{
					std::lock_guard<std::mutex> lock(st.mtx);
					st.gpuAppActive = active;
				}
				st.cv.notify_one();
			});
			QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
				auto &st = State();
				{
					std::lock_guard<std::mutex> lock(st.mtx);
					st.gpuStop = true;
					++st.gpuGen;
				}
				st.cv.notify_all();
				if (st.gpuThread.joinable()) {
					st.gpuThread.join();
				}
				st.surface.reset();
				st.frontCrisp = QImage();
				st.frontBlurred = QImage();
				st.previews.clear();
				st.previewWaiters.clear();
				st.targets.clear();
			});
		}
	}
	return s;
}

void EnsureGpuStarted() {
	auto &s = State();
	if (s.gpuStarted || s.gpuFailed) {
		return;
	}
	s.gpuStarted = true;
	s.surface = std::make_unique<QOffscreenSurface>();
	s.surface->setFormat(QSurfaceFormat::defaultFormat());
	s.surface->create();
	if (!s.surface->isValid()) {
		s.surface.reset();
		s.gpuFailed = true;
		ScheduleCpuFallback();
		return;
	}
	s.gpuThread = std::thread([&s] { RunGpuLoop(&s); });
}

[[nodiscard]] bool HasVisibleTopWindow() {
	for (const auto top : QApplication::topLevelWidgets()) {
		if (top && top->isVisible() && !top->isMinimized()) {
			return true;
		}
	}
	return false;
}

void RegisterTarget(const QWidget *widget) {
	if (!widget) {
		return;
	}
	auto &targets = State().targets;
	const auto now = crl::now();
	for (auto &entry : targets) {
		if (entry.widget == widget) {
			entry.lastSeen = now;
			return;
		}
	}
	if (targets.size() >= 32) {
		targets.erase(targets.begin());
	}
	targets.push_back({ widget, now });
}

void RepaintTargets() {
	auto &targets = State().targets;
	const auto now = crl::now();
	auto writeIdx = size_t(0);
	for (auto i = size_t(0); i < targets.size(); ++i) {
		auto &entry = targets[i];
		const auto w = entry.widget.data();
		if (!w) {
			continue;
		}
		const auto top = w->window();
		const auto visible = w->isVisible()
			&& !w->size().isEmpty()
			&& top
			&& top->isVisible()
			&& !top->isMinimized();
		if (!visible && (now - entry.lastSeen) > crl::time(10000)) {
			continue;
		}
		targets[writeIdx++] = entry;
		if (visible) {
			const_cast<QWidget*>(w)->update();
		}
	}
	targets.resize(writeIdx);
}

void ScheduleCpuFallback() {
	auto &s = State();
	const auto styleId = EffectiveStyle();
	if (styleId <= 0 || Maw::VideoBg::Active() || s.lastWindowSize.isEmpty()) {
		return;
	}
	if (s.cpuInFlight) {
		s.cpuDirty = true;
		return;
	}
	const auto accent = Maw::Glass::AccentColor();
	const auto dark = Window::Theme::IsNightMode();
	const auto targetSize = AdaptiveRenderSize(s.lastWindowSize, false);
	if (targetSize.isEmpty()) {
		return;
	}
	const auto gen = s.generation;
	const auto phase = (styleId == 4) ? 0.6f : 0.35f;
	s.cpuInFlight = true;
	s.cpuDirty = false;
	crl::async([gen, styleId, targetSize, accent, dark, phase] {
		auto crisp = RenderStyleImage(styleId, targetSize, accent, dark, phase);
		auto blurred = MakeBlurredCopy(crisp);
		crl::on_main([gen, crisp = std::move(crisp), blurred = std::move(blurred)]() mutable {
			auto &st = State();
			st.cpuInFlight = false;
			if (st.generation == gen) {
				std::lock_guard<std::mutex> lock(st.mtx);
				st.frontCrisp = std::move(crisp);
				st.frontBlurred = std::move(blurred);
			}
			RepaintTargets();
			if (st.cpuDirty) {
				st.cpuDirty = false;
				ScheduleCpuFallback();
			}
		});
	});
}

void SyncGpuState(bool clearBuffer) {
	auto &s = State();
	const auto styleId = EffectiveStyle();
	const auto active = Active() && !s.lastWindowSize.isEmpty();
	const auto accent = Maw::Glass::AccentColor();
	const auto dark = Window::Theme::IsNightMode();
	const auto isStatic = Extera::Bool(u"maw_opt_static_md3e"_q)
		|| (Maw::Glass::AnimIntensity() <= 0);
	const auto lite = Extera::Bool(u"maw_opt_lite_glass"_q);
	const auto targetSize = AdaptiveRenderSize(s.lastWindowSize, true);

	if (active) {
		EnsureGpuStarted();
	}
	bool fallback = false;
	{
		std::lock_guard<std::mutex> lock(s.mtx);
		fallback = s.gpuFailed;
		s.gpuWantActive = active;
		s.gpuStyle = styleId;
		s.gpuTargetSize = targetSize;
		s.gpuAccent = accent;
		s.gpuDark = dark;
		s.gpuStatic = isStatic;
		const auto targetFps = lite ? std::min(ConfiguredFps(), 20) : ConfiguredFps();
		s.gpuIntervalMs = std::max(8, int(std::round(1000.0 / std::max(10, targetFps))));
		s.gpuAppActive = (QApplication::applicationState() == Qt::ApplicationActive)
			|| !Extera::Bool(u"maw_opt_pause_bg"_q);
		if (clearBuffer) {
			++s.gpuGen;
			s.frontCrisp = QImage();
			s.frontBlurred = QImage();
		}
	}
	s.cv.notify_one();
	if (fallback && active) {
		ScheduleCpuFallback();
	}
}

} // namespace

int SelectedStyle() {
	return std::clamp(Extera::Int(u"maw_studio_bg_style"_q), kStyleRandom, kCount);
}

int EffectiveStyle() {
	const auto sel = SelectedStyle();
	if (sel == kStyleOff) {
		return kStyleOff;
	}
	if (sel >= 1 && sel <= kCount) {
		return sel;
	}
	auto &s = State();
	if (s.randomPick < 1 || s.randomPick > kCount) {
		s.randomPick = QRandomGenerator::global()->bounded(1, kCount + 1);
	}
	return s.randomPick;
}

bool Active() {
	return !Maw::VideoBg::Active()
		&& Maw::Glass::ShouldUseAtmosphericWallpaper()
		&& (EffectiveStyle() >= 1);
}

QString Name(int styleId) {
	if (styleId == kStyleRandom) {
		return u"Случайно"_q;
	}
	if (styleId < 1 || styleId > kCount) {
		return u"Классический фон (выкл)"_q;
	}
	return QString::fromUtf8(kPresets[styleId - 1].name);
}

QString Description(int styleId) {
	if (styleId < 1 || styleId > kCount) {
		return QString();
	}
	return QString::fromUtf8(kPresets[styleId - 1].desc);
}

void SetStyle(int styleId) {
	const auto clamped = std::clamp(styleId, kStyleRandom, kCount);
	Extera::Config::Instance().setInt(u"maw_studio_bg_style"_q, clamped);
	if (clamped == kStyleRandom) {
		State().randomPick = QRandomGenerator::global()->bounded(1, kCount + 1);
	}
	Reload();
}

void Reload() {
	auto &s = State();
	++s.generation;
	SyncGpuState(true);
	RepaintTargets();
}

void ClearCaches() {
	auto &s = State();
	s.previews.clear();
	s.previewWaiters.clear();
	// Keep the active front buffer intact while a window is visible on screen
	// (e.g. behind another app) so the wallpaper never flashes solid black.
	if (!HasVisibleTopWindow()) {
		++s.generation;
		{
			std::lock_guard<std::mutex> lock(s.mtx);
			++s.gpuGen;
			s.frontCrisp = QImage();
			s.frontBlurred = QImage();
		}
	}
}

QImage Preview(
		int styleId,
		const QSize &size,
		const QColor &accent,
		bool dark,
		Fn<void()> onReady) {
	if (styleId < 1 || styleId > kCount || size.width() < 2 || size.height() < 2) {
		return QImage();
	}
	auto &s = State();
	const PreviewKey key{ styleId, size.width(), size.height(), accent.rgb(), dark };
	if (const auto it = s.previews.find(key); it != s.previews.end()) {
		return it->second;
	}
	auto &waiters = s.previewWaiters[key];
	const auto alreadyRunning = !waiters.empty();
	if (onReady && waiters.size() < 4) {
		waiters.push_back(std::move(onReady));
	}
	if (alreadyRunning) {
		return QImage();
	}
	crl::async([key, accent] {
		const auto phase = (key.styleId == 4) ? 0.6f : 0.35f;
		auto img = RenderStyleImage(key.styleId, QSize(key.w, key.h), accent, key.dark, phase);
		crl::on_main([key, img = std::move(img)]() mutable {
			auto &st = State();
			if (!img.isNull()) {
				st.previews[key] = std::move(img);
			}
			if (const auto it = st.previewWaiters.find(key); it != st.previewWaiters.end()) {
				auto list = std::move(it->second);
				st.previewWaiters.erase(it);
				for (auto &cb : list) {
					if (cb) {
						cb();
					}
				}
			}
		});
	});
	return QImage();
}

void ShowPickerBox(
		Window::SessionController *controller,
		Fn<void()> onPicked) {
	if (!controller) {
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Стандартные живые обои MawGram"_q));
		box->setWidth(st::boxWideWidth);

		const auto content = box->verticalLayout();
		const auto grid = content->add(
			object_ptr<Ui::RpWidget>(content),
			st::boxRowPadding);
		grid->resize(grid->width(), 248);
		grid->setCursor(style::cur_pointer);
		grid->setMouseTracking(true);

		struct PickerState {
			int hovered = -99;
		};
		const auto st = grid->lifetime().make_state<PickerState>();

		const auto cellRect = [=](int slot) -> QRectF {
			const auto gap = 10.;
			const auto totalW = std::max(180., qreal(grid->width()));
			if (slot < kCount) {
				const auto cw = (totalW - gap * 2.) / 3.;
				const auto col = slot % 3;
				const auto row = slot / 3;
				return QRectF(col * (cw + gap), 4. + row * 94., cw, 84.);
			}
			const auto bw = (totalW - gap) / 2.;
			const auto col = slot - kCount;
			return QRectF(col * (bw + gap), 198., bw, 40.);
		};
		const auto slotId = [](int slot) -> int {
			if (slot < kCount) return slot + 1;
			return (slot == kCount) ? kStyleRandom : kStyleOff;
		};

		const auto apply = [=](int id) {
			Extera::Config::Instance().setBool(u"maw_video_bg_enabled"_q, false);
			Maw::VideoBg::Reload();
			SetStyle(id);
			Maw::Glass::SyncMd3Palette();
			if (onPicked) {
				onPicked();
			}
			grid->update();
			for (const auto top : QApplication::topLevelWidgets()) {
				if (top && top->isVisible()) {
					top->update();
					for (const auto ch : top->findChildren<QWidget*>()) {
						if (ch && ch->isVisible()) {
							ch->update();
						}
					}
				}
			}
		};

		grid->paintRequest() | rpl::on_next([=](QRect) {
			QPainter p(grid);
			auto hq = PainterHighQualityEnabler(p);
			const auto accent = Maw::Glass::AccentColor();
			const auto dark = Window::Theme::IsNightMode();
			const auto selId = SelectedStyle();
			const auto effId = EffectiveStyle();
			const auto videoOn = Maw::VideoBg::Enabled();
			const auto guard = QPointer<Ui::RpWidget>(grid);

			for (auto slot = 0; slot < kCount + 2; ++slot) {
				const auto r = cellRect(slot);
				const auto id = slotId(slot);
				const auto selected = !videoOn && (selId == id);
				const auto randomActive = !videoOn && (selId == kStyleRandom) && (id == effId);
				const auto hovered = (st->hovered == slot);

				if (slot < kCount) {
					const auto thumb = Preview(
						id,
						QSize(std::max(1, int(r.width())), std::max(1, int(r.height()))),
						accent,
						dark,
						[=] { if (guard) guard->update(); });
					QPainterPath clip;
					clip.addRoundedRect(r, 12., 12.);
					p.save();
					p.setClipPath(clip);
					if (!thumb.isNull()) {
						p.drawImage(r, thumb);
					} else {
						p.fillRect(r, st::windowBgOver->c);
					}
					QLinearGradient sc(r.left(), r.bottom() - 28., r.left(), r.bottom());
					sc.setColorAt(0., QColor(0, 0, 0, 0));
					sc.setColorAt(1., QColor(0, 0, 0, 205));
					p.fillRect(QRectF(r.left(), r.bottom() - 28., r.width(), 28.), sc);

					QFont nf = st::semiboldFont;
					nf.setPixelSize(11);
					p.setFont(nf);
					p.setPen(Qt::white);
					p.drawText(
						QRectF(r.left() + 8., r.bottom() - 21., r.width() - 16., 16.),
						Qt::AlignLeft | Qt::AlignVCenter,
						QFontMetrics(nf).elidedText(Name(id), Qt::ElideRight, std::max(10, int(r.width() - 16.))));
					p.restore();

					if (selected) {
						p.setPen(QPen(accent, 2.4));
						p.setBrush(Qt::NoBrush);
						p.drawRoundedRect(r.adjusted(1., 1., -1., -1.), 12., 12.);
					} else if (randomActive) {
						p.setPen(QPen(Maw::Glass::BlendColors(accent, Qt::white, 0.25), 1.6, Qt::DashLine));
						p.setBrush(Qt::NoBrush);
						p.drawRoundedRect(r.adjusted(0.8, 0.8, -0.8, -0.8), 12., 12.);
					} else if (hovered) {
						p.setPen(QPen(QColor(255, 255, 255, 110), 1.2));
						p.setBrush(Qt::NoBrush);
						p.drawRoundedRect(r.adjusted(0.6, 0.6, -0.6, -0.6), 12., 12.);
					}
				} else {
					p.setPen(selected ? Qt::NoPen : QPen(st::windowSubTextFg->c, 1.0));
					p.setBrush(selected ? accent : (hovered ? st::windowBgOver->c : Qt::transparent));
					if (!selected) p.setOpacity(0.75);
					p.drawRoundedRect(r, 20., 20.);
					p.setOpacity(1.0);
					QFont bf = st::semiboldFont;
					bf.setPixelSize(12);
					p.setFont(bf);
					const auto luma = 0.299 * accent.red() + 0.587 * accent.green() + 0.114 * accent.blue();
					p.setPen(selected ? (luma > 155. ? QColor(20, 18, 24) : Qt::white) : st::windowFg->c);
					p.drawText(r, Qt::AlignCenter, Name(id));
				}
			}
		}, grid->lifetime());

		base::install_event_filter(grid, [=](not_null<QEvent*> e) {
			const auto hit = [&](QPointF pos) {
				for (auto slot = 0; slot < kCount + 2; ++slot) {
					if (cellRect(slot).contains(pos)) return slot;
				}
				return -1;
			};
			if (e->type() == QEvent::MouseMove) {
				const auto s = hit(static_cast<QMouseEvent*>(e.get())->position());
				if (s != st->hovered) {
					st->hovered = s;
					grid->update();
				}
			} else if (e->type() == QEvent::Leave) {
				st->hovered = -1;
				grid->update();
			} else if (e->type() == QEvent::MouseButtonRelease) {
				const auto me = static_cast<QMouseEvent*>(e.get());
				const auto s = hit(me->position());
				if (me->button() == Qt::LeftButton && s >= 0) {
					apply(slotId(s));
					return base::EventFilterResult::Cancel;
				}
			}
			return base::EventFilterResult::Continue;
		});

		// Resolution & FPS selectors
		const auto perfWidget = content->add(
			object_ptr<Ui::RpWidget>(content),
			st::boxRowPadding);
		perfWidget->resize(perfWidget->width(), 124);
		perfWidget->setCursor(style::cur_pointer);
		perfWidget->setMouseTracking(true);

		constexpr std::array<int, 5> kResOpts = { 640, 720, 1024, 1280, 1600 };
		constexpr std::array<int, 5> kFpsOpts = { 15, 24, 30, 45, 60 };
		struct PerfState {
			int hoveredRow = -1;
			int hoveredCol = -1;
		};
		const auto pst = perfWidget->lifetime().make_state<PerfState>();

		const auto pillRect = [=](int row, int col) -> QRectF {
			const auto gap = 6.;
			const auto totalW = std::max(180., qreal(perfWidget->width()));
			const auto cw = (totalW - gap * 4.) / 5.;
			const auto y = (row == 0) ? 24. : 84.;
			return QRectF(col * (cw + gap), y, cw, 32.);
		};

		perfWidget->paintRequest() | rpl::on_next([=](QRect) {
			QPainter p(perfWidget);
			auto hq = PainterHighQualityEnabler(p);
			const auto accent = Maw::Glass::AccentColor();
			const auto curRes = ConfiguredMaxEdge();
			const auto curFps = ConfiguredFps();
			const auto luma = 0.299 * accent.red() + 0.587 * accent.green() + 0.114 * accent.blue();
			const auto onAccent = (luma > 155.) ? QColor(20, 18, 24) : QColor(255, 255, 255);

			QFont lf = st::semiboldFont;
			lf.setPixelSize(12);
			p.setFont(lf);
			p.setPen(st::windowSubTextFg->c);
			p.drawText(
				QRectF(0., 2., perfWidget->width(), 18.),
				Qt::AlignLeft | Qt::AlignVCenter,
				u"Разрешение рендера: "_q + QString::number(curRes) + u" px"_q);
			p.drawText(
				QRectF(0., 62., perfWidget->width(), 18.),
				Qt::AlignLeft | Qt::AlignVCenter,
				u"Частота кадров: "_q + QString::number(curFps) + u" FPS"_q);

			QFont bf = st::semiboldFont;
			bf.setPixelSize(11);
			p.setFont(bf);
			for (auto row = 0; row < 2; ++row) {
				for (auto col = 0; col < 5; ++col) {
					const auto r = pillRect(row, col);
					const auto val = (row == 0) ? kResOpts[col] : kFpsOpts[col];
					const auto selected = (row == 0) ? (curRes == val) : (curFps == val);
					const auto hovered = (pst->hoveredRow == row && pst->hoveredCol == col);
					p.setPen(selected ? Qt::NoPen : QPen(st::windowSubTextFg->c, 0.9));
					p.setBrush(selected ? accent : (hovered ? st::windowBgOver->c : Qt::transparent));
					if (!selected) p.setOpacity(0.75);
					p.drawRoundedRect(r, 16., 16.);
					p.setOpacity(1.0);
					p.setPen(selected ? onAccent : st::windowFg->c);
					const auto label = (row == 0)
						? (QString::number(val) + u"p"_q)
						: (QString::number(val) + u" fps"_q);
					p.drawText(r, Qt::AlignCenter, label);
				}
			}
		}, perfWidget->lifetime());

		base::install_event_filter(perfWidget, [=](not_null<QEvent*> e) {
			const auto hit = [&](QPointF pos) -> std::pair<int, int> {
				for (auto row = 0; row < 2; ++row) {
					for (auto col = 0; col < 5; ++col) {
						if (pillRect(row, col).contains(pos)) {
							return { row, col };
						}
					}
				}
				return { -1, -1 };
			};
			if (e->type() == QEvent::MouseMove) {
				const auto [r, c] = hit(static_cast<QMouseEvent*>(e.get())->position());
				if (r != pst->hoveredRow || c != pst->hoveredCol) {
					pst->hoveredRow = r;
					pst->hoveredCol = c;
					perfWidget->update();
				}
			} else if (e->type() == QEvent::Leave) {
				pst->hoveredRow = -1;
				pst->hoveredCol = -1;
				perfWidget->update();
			} else if (e->type() == QEvent::MouseButtonRelease) {
				const auto me = static_cast<QMouseEvent*>(e.get());
				const auto [r, c] = hit(me->position());
				if (me->button() == Qt::LeftButton && r >= 0 && c >= 0) {
					if (r == 0) {
						Extera::Config::Instance().setInt(u"maw_studio_bg_res"_q, kResOpts[c]);
					} else {
						Extera::Config::Instance().setInt(u"maw_studio_bg_fps"_q, kFpsOpts[c]);
					}
					SyncGpuState(false);
					perfWidget->update();
					return base::EventFilterResult::Cancel;
				}
			}
			return base::EventFilterResult::Continue;
		});

		box->addButton(rpl::single(u"Готово"_q), [=] { box->closeBox(); });
	}));
}

bool Paint(
		QPainter &p,
		const QWidget *widget,
		const QRect &rect,
		bool blurred) {
	if (!widget || rect.isEmpty()) {
		return false;
	}
	const auto styleId = EffectiveStyle();
	if (styleId <= 0 || Maw::VideoBg::Active()) {
		return false;
	}
	const auto topLevel = widget->window();
	const auto windowSize = topLevel ? topLevel->size() : widget->size();
	if (windowSize.isEmpty()) {
		return false;
	}

	auto &s = State();
	const auto accent = Maw::Glass::AccentColor();
	const auto dark = Window::Theme::IsNightMode();
	const auto needReset = (s.lastStyle != styleId)
		|| (s.lastAccent != accent)
		|| (s.lastDark != dark)
		|| (s.lastWindowSize != windowSize);

	RegisterTarget(widget);
	if (needReset) {
		const auto styleChanged = (s.lastStyle != styleId)
			|| (s.lastAccent != accent)
			|| (s.lastDark != dark);
		s.lastWindowSize = windowSize;
		s.lastStyle = styleId;
		s.lastAccent = accent;
		s.lastDark = dark;
		++s.generation;
		SyncGpuState(styleChanged);
	}

	if (blurred) {
		s.lastBlurredPaintAt.store(crl::now(), std::memory_order_relaxed);
	}

	QImage img;
	{
		std::lock_guard<std::mutex> lock(s.mtx);
		img = (blurred && !s.frontBlurred.isNull()) ? s.frontBlurred : s.frontCrisp;
	}
	if (img.isNull()) {
		if (!needReset) {
			SyncGpuState(false);
		}
		const auto pal = MakePalette(accent, dark);
		p.fillRect(rect, QColor::fromRgbF(pal.voidCol.x, pal.voidCol.y, pal.voidCol.z));
		return true;
	}

	const auto origin = topLevel
		? widget->mapTo(topLevel, rect.topLeft())
		: rect.topLeft();
	if (img.size() == windowSize) {
		p.drawImage(rect, img, QRect(origin, rect.size()));
	} else {
		const auto sx = qreal(img.width()) / std::max(1, windowSize.width());
		const auto sy = qreal(img.height()) / std::max(1, windowSize.height());
		const auto srcF = QRectF(
			origin.x() * sx,
			origin.y() * sy,
			rect.width() * sx,
			rect.height() * sy);
		p.save();
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.drawImage(QRectF(rect), img, srcF);
		p.restore();
	}
	return true;
}

} // namespace Maw::StudioBg
