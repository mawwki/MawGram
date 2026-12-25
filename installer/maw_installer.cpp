#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <objidl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define IDI_APPICON 101
#define IDR_LOGO_PNG 102

using namespace Gdiplus;
namespace fs = std::filesystem;

namespace {

constexpr float kPi = 3.14159265359f;
constexpr float kTau = 6.28318530718f;
constexpr int kLogicalW = 760;
constexpr int kLogicalH = 468;
constexpr UINT_PTR kAnimTimerId = 1;
constexpr const char kZipMagic[8] = { 'M','A','W','Z','I','P','0','1' };

// Authentic MawGram #A6979C (Dusty Rose-Mauve) palette
constexpr BYTE kAccR = 166, kAccG = 151, kAccB = 156; // #A6979C
constexpr BYTE kAccHiR = 204, kAccHiG = 190, kAccHiB = 195;
constexpr BYTE kOnAccR = 24, kOnAccG = 20, kOnAccB = 22;

struct ZipFooter {
	char magic[8];
	uint64_t offset;
	uint64_t size;
};

struct Vec3 {
	float x = 0.f, y = 0.f, z = 0.f;
};

[[nodiscard]] inline Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
[[nodiscard]] inline Vec3 operator*(Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
[[nodiscard]] inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
[[nodiscard]] inline float Smoothstep(float e0, float e1, float x) {
	const auto t = Clamp01((x - e0) / (e1 - e0));
	return t * t * (3.f - 2.f * t);
}
[[nodiscard]] inline Vec3 Mix(Vec3 a, Vec3 b, float t) {
	t = Clamp01(t);
	return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
}
[[nodiscard]] inline Vec3 Normalize(Vec3 v) {
	const auto l2 = v.x * v.x + v.y * v.y + v.z * v.z;
	if (l2 <= 1e-8f) return { 0.f, 0.f, 1.f };
	const auto inv = 1.f / std::sqrt(l2);
	return { v.x * inv, v.y * inv, v.z * inv };
}
[[nodiscard]] inline float Aces(float x) {
	return Clamp01((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

struct BackdropLayers {
	std::unique_ptr<Bitmap> crisp;
	std::unique_ptr<Bitmap> blurred;
};

void BoxBlurRGBA(std::vector<uint32_t> &src, std::vector<uint32_t> &dst, int w, int h, int rad) {
	dst.resize(src.size());
	const int span = rad * 2 + 1;
	for (int y = 0; y < h; ++y) {
		int r = 0, g = 0, b = 0;
		const int row = y * w;
		for (int x = -rad; x <= rad; ++x) {
			const uint32_t c = src[row + std::clamp(x, 0, w - 1)];
			r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255;
		}
		for (int x = 0; x < w; ++x) {
			dst[row + x] = 0xFF000000u | (uint32_t(r / span) << 16) | (uint32_t(g / span) << 8) | uint32_t(b / span);
			const uint32_t rem = src[row + std::clamp(x - rad, 0, w - 1)];
			const uint32_t add = src[row + std::clamp(x + rad + 1, 0, w - 1)];
			r += int((add >> 16) & 255) - int((rem >> 16) & 255);
			g += int((add >> 8) & 255) - int((rem >> 8) & 255);
			b += int(add & 255) - int(rem & 255);
		}
	}
	for (int x = 0; x < w; ++x) {
		int r = 0, g = 0, b = 0;
		for (int y = -rad; y <= rad; ++y) {
			const uint32_t c = dst[std::clamp(y, 0, h - 1) * w + x];
			r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255;
		}
		for (int y = 0; y < h; ++y) {
			src[y * w + x] = 0xFF000000u | (uint32_t(r / span) << 16) | (uint32_t(g / span) << 8) | uint32_t(b / span);
			const uint32_t rem = dst[std::clamp(y - rad, 0, h - 1) * w + x];
			const uint32_t add = dst[std::clamp(y + rad + 1, 0, h - 1) * w + x];
			r += int((add >> 16) & 255) - int((rem >> 16) & 255);
			g += int((add >> 8) & 255) - int((rem >> 8) & 255);
			b += int(add & 255) - int(rem & 255);
		}
	}
}

std::unique_ptr<Bitmap> BitmapFromPixels(const std::vector<uint32_t> &px, int w, int h) {
	auto bmp = std::make_unique<Bitmap>(w, h, PixelFormat32bppARGB);
	BitmapData bd{};
	Rect lockR(0, 0, w, h);
	if (bmp->LockBits(&lockR, ImageLockModeWrite, PixelFormat32bppARGB, &bd) == Ok) {
		for (int y = 0; y < h; ++y) {
			std::memcpy(reinterpret_cast<uint8_t*>(bd.Scan0) + y * bd.Stride, &px[y * w], size_t(w) * 4);
		}
		bmp->UnlockBits(&bd);
	}
	return bmp;
}

// Signature MawGram #A6979C warm rose-mauve studio silk backdrop + real Gaussian blur for glass!
BackdropLayers BuildMawGramBackdrop(int w, int h) {
	std::vector<uint32_t> px(size_t(w) * size_t(h));
	const float invW = 1.f / float(w);
	const float invH = 1.f / float(h);
	const float aspect = float(w) * invH;

	// Pure MawGram #A6979C tonal palette (zero blue/cyan!)
	const Vec3 voidCol   = { 0.048f, 0.041f, 0.045f };
	const Vec3 deepCol   = { 0.145f, 0.118f, 0.130f };
	const Vec3 midCol    = { 0.365f, 0.310f, 0.335f };
	const Vec3 brightCol = { 0.651f, 0.592f, 0.612f }; // #A6979C
	const Vec3 warmCol   = { 0.560f, 0.455f, 0.490f };
	const Vec3 specCol   = { 0.945f, 0.918f, 0.928f };

	const Vec3 L1 = Normalize({ -0.45f, 0.62f, 0.64f });
	const Vec3 L2 = Normalize({ 0.68f, -0.22f, 0.56f });
	const Vec3 H1 = Normalize({ L1.x, L1.y, L1.z + 1.f });

	constexpr int N = 11;
	std::array<float, N> baseAng{};
	for (int i = 0; i < N; ++i) {
		baseAng[i] = -0.10f + 1.72f * (float(i) / float(N - 1));
	}

	for (int py = 0; py < h; ++py) {
		const float uvY = 1.f - (float(py) + 0.5f) * invH;
		const float pY = uvY - 0.5f;
		const float dy = pY + 0.64f;
		for (int pxX = 0; pxX < w; ++pxX) {
			const float uvX = (float(pxX) + 0.5f) * invW;
			const float pX = (uvX - 0.5f) * aspect;
			const float dx = pX - 0.90f;
			const float r = std::sqrt(dx * dx + dy * dy);
			const float ang = std::atan2(dy, -dx);
			const float smoothR = Smoothstep(0.06f, 0.52f, r);
			const float edgeAA = 0.022f + 0.018f / std::max(r, 0.25f);

			const float g1 = std::exp(-((uvX - 0.18f) * (uvX - 0.18f) + (uvY - 0.78f) * (uvY - 0.78f)) * 2.6f);
			const float g2 = std::exp(-((uvX - 0.84f) * (uvX - 0.84f) + (uvY - 0.20f) * (uvY - 0.20f)) * 3.0f);
			Vec3 col = voidCol + deepCol * (0.45f + 0.80f * g1) + warmCol * (0.16f * g2);

			for (int i = 0; i < N; ++i) {
				if (std::fabs(ang - baseAng[i]) > 0.27f) continue;
				const float fi = float(i);
				const float iNorm = fi / float(N - 1);
				const float wv = 0.095f * std::sin(r * 4.0f + iNorm * 5.0f)
					+ 0.040f * std::sin(r * 7.6f - iNorm * 8.0f);
				const float bladeAng = baseAng[i] + wv * smoothR;
				const float halfW = 0.042f + 0.020f * (0.5f + 0.5f * std::sin(r * 3.2f + iNorm * 4.0f));
				const float d = (ang - bladeAng) / halfW;
				if (d < -1.45f || d > 1.15f) continue;

				const float shadow = std::exp(-std::max(d + 0.88f, 0.f) * 3.6f) * Smoothstep(-1.40f, -0.55f, d);
				col = col * (1.f - 0.82f * shadow);

				const float inside = Smoothstep(-1.f - edgeAA, -1.f + edgeAA, d)
					* (1.f - Smoothstep(1.f - edgeAA, 1.f + edgeAA, d));
				if (inside > 0.002f) {
					const float u = std::clamp(d, -1.f, 1.f);
					const float nz = std::sqrt(std::max(0.02f, 1.f - u * u));
					const Vec3 Nrm = Normalize({ u * 0.84f, -0.22f + wv * 2.1f, nz });
					const float diff1 = std::max(Dot(Nrm, L1), 0.f);
					const float diff2 = std::max(Dot(Nrm, L2), 0.f);
					const float spec1 = std::pow(std::max(Dot(H1, Nrm), 0.f), 38.f);
					const float fres = std::pow(1.f - std::max(Nrm.z, 0.f), 3.0f);

					Vec3 base = Mix(deepCol, midCol, Smoothstep(-0.80f, 0.45f, u));
					base = Mix(base, Mix(brightCol, warmCol, iNorm * 0.50f), Smoothstep(-0.10f, 0.82f, diff1) * 0.82f);
					const float ao = 0.24f + 0.76f * Smoothstep(-1.02f, -0.32f, u);
					Vec3 lit = base * ((0.22f + 0.94f * diff1) * ao);
					lit = lit + warmCol * (diff2 * 0.24f);
					lit = lit + specCol * (spec1 * 0.65f + fres * 0.22f);
					const float rimArg = (u - 0.90f) * 26.f;
					lit = lit + specCol * (std::exp(-rimArg * rimArg) * 0.48f);
					col = Mix(col, lit, inside);
				}
			}

			const float vig = 1.f - 0.34f * ((uvX - 0.5f) * (uvX - 0.5f) + (uvY - 0.5f) * (uvY - 0.5f));
			col = col * vig;

			const uint32_t rr = uint32_t(Aces(col.x * 1.08f) * 255.f + 0.5f);
			const uint32_t gg = uint32_t(Aces(col.y * 1.08f) * 255.f + 0.5f);
			const uint32_t bb = uint32_t(Aces(col.z * 1.08f) * 255.f + 0.5f);
			px[size_t(py) * size_t(w) + size_t(pxX)] = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
		}
	}

	BackdropLayers out;
	out.crisp = BitmapFromPixels(px, w, h);

	const int bw = std::max(32, w / 2);
	const int bh = std::max(32, h / 2);
	std::vector<uint32_t> smallPx(size_t(bw) * size_t(bh));
	for (int y = 0; y < bh; ++y) {
		for (int x = 0; x < bw; ++x) {
			smallPx[size_t(y) * bw + x] = px[size_t(y * 2) * w + (x * 2)];
		}
	}
	std::vector<uint32_t> tmp;
	BoxBlurRGBA(smallPx, tmp, bw, bh, 12);
	BoxBlurRGBA(smallPx, tmp, bw, bh, 12);
	BoxBlurRGBA(smallPx, tmp, bw, bh, 10);
	out.blurred = BitmapFromPixels(smallPx, bw, bh);
	return out;
}

struct SpringVal {
	float value = 0.f;
	float target = 0.f;
	float vel = 0.f;
	void snap(float v) { value = target = v; vel = 0.f; }
	void step(float dt) {
		constexpr float kOmega = 12.0f;
		constexpr float kZeta = 0.65f;
		const float accel = -(kOmega * kOmega) * (value - target) - 2.f * kZeta * kOmega * vel;
		vel += accel * dt;
		value += vel * dt;
		if (std::fabs(value - target) < 0.001f && std::fabs(vel) < 0.001f) {
			value = target; vel = 0.f;
		}
	}
};

void AddRoundedRect(GraphicsPath &path, RectF r, float tl, float tr, float br, float bl) {
	const float maxR = std::min(r.Width, r.Height) * 0.5f;
	tl = std::min(tl, maxR); tr = std::min(tr, maxR);
	br = std::min(br, maxR); bl = std::min(bl, maxR);
	if (tl > 0.5f) path.AddArc(r.X, r.Y, tl * 2.f, tl * 2.f, 180.f, 90.f);
	else path.AddLine(r.X, r.Y, r.X, r.Y);
	if (tr > 0.5f) path.AddArc(r.X + r.Width - tr * 2.f, r.Y, tr * 2.f, tr * 2.f, 270.f, 90.f);
	else path.AddLine(r.X + r.Width, r.Y, r.X + r.Width, r.Y);
	if (br > 0.5f) path.AddArc(r.X + r.Width - br * 2.f, r.Y + r.Height - br * 2.f, br * 2.f, br * 2.f, 0.f, 90.f);
	else path.AddLine(r.X + r.Width, r.Y + r.Height, r.X + r.Width, r.Y + r.Height);
	if (bl > 0.5f) path.AddArc(r.X, r.Y + r.Height - bl * 2.f, bl * 2.f, bl * 2.f, 90.f, 90.f);
	else path.AddLine(r.X, r.Y + r.Height, r.X, r.Y + r.Height);
	path.CloseFigure();
}

void AddRoundedRect(GraphicsPath &path, RectF r, float rad) {
	AddRoundedRect(path, r, rad, rad, rad, rad);
}

void AddScallopedCookie(GraphicsPath &path, float cx, float cy, float radius, int lobes, float amp, float rotDeg) {
	const float rot = rotDeg * kPi / 180.f;
	const float baseR = radius * (1.f - amp);
	const int steps = lobes * 10;
	std::vector<PointF> pts;
	pts.reserve(steps);
	for (int i = 0; i < steps; ++i) {
		const float a = (kTau * i) / float(steps);
		const float r = baseR + radius * amp * std::cos(lobes * a);
		pts.emplace_back(cx + r * std::cos(a + rot), cy + r * std::sin(a + rot));
	}
	path.AddClosedCurve(pts.data(), int(pts.size()), 0.35f);
}

void AddOrganicBlob(GraphicsPath &path, float cx, float cy, float radius, int lobes, float amp1, float amp2, float phaseDeg) {
	const float ph = phaseDeg * kPi / 180.f;
	const int steps = 72;
	std::vector<PointF> pts;
	pts.reserve(steps);
	for (int i = 0; i < steps; ++i) {
		const float a = (kTau * i) / float(steps);
		const float r = radius * (0.82f + amp1 * std::sin(lobes * a + ph) + amp2 * std::cos((lobes - 2) * a - ph * 1.3f));
		pts.emplace_back(cx + r * std::cos(a), cy + r * std::sin(a));
	}
	path.AddClosedCurve(pts.data(), int(pts.size()), 0.45f);
}

std::unique_ptr<Bitmap> LoadPngResource(HINSTANCE hInst, int resId) {
	HRSRC hRes = FindResourceW(hInst, MAKEINTRESOURCEW(resId), RT_RCDATA);
	if (!hRes) return nullptr;
	HGLOBAL hData = LoadResource(hInst, hRes);
	if (!hData) return nullptr;
	const auto sz = SizeofResource(hInst, hRes);
	const auto *ptr = LockResource(hData);
	if (!ptr || sz == 0) return nullptr;
	HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, sz);
	if (!hMem) return nullptr;
	std::memcpy(GlobalLock(hMem), ptr, sz);
	GlobalUnlock(hMem);
	IStream *stream = nullptr;
	if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream))) {
		GlobalFree(hMem);
		return nullptr;
	}
	auto bmp = std::make_unique<Bitmap>(stream);
	stream->Release();
	return (bmp->GetLastStatus() == Ok) ? std::move(bmp) : nullptr;
}

std::wstring DefaultInstallDir() {
	wchar_t appData[MAX_PATH]{};
	if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
		return std::wstring(appData) + L"\\MawGram";
	}
	return L"C:\\MawGram";
}

bool IsForbiddenTelegramDir(const std::wstring &dir) {
	std::wstring lower = dir;
	std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
	while (!lower.empty() && (lower.back() == L'\\' || lower.back() == L'/')) lower.pop_back();
	return lower.ends_with(L"\\telegram desktop") || lower == L"telegram desktop";
}

std::wstring ProcessImagePath(DWORD pid) {
	std::wstring result;
	if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
		wchar_t buf[MAX_PATH * 2]{};
		DWORD sz = DWORD(std::size(buf));
		if (QueryFullProcessImageNameW(h, 0, buf, &sz)) {
			result.assign(buf, sz);
		}
		CloseHandle(h);
	}
	return result;
}

bool PathStartsWithDir(const std::wstring &path, const std::wstring &dir) {
	if (path.empty() || dir.empty()) return false;
	std::wstring lp = path, ld = dir;
	std::transform(lp.begin(), lp.end(), lp.begin(), ::towlower);
	std::transform(ld.begin(), ld.end(), ld.begin(), ::towlower);
	std::replace(lp.begin(), lp.end(), L'/', L'\\');
	std::replace(ld.begin(), ld.end(), L'/', L'\\');
	while (!ld.empty() && ld.back() == L'\\') ld.pop_back();
	return lp.size() > ld.size()
		&& lp.compare(0, ld.size(), ld) == 0
		&& lp[ld.size()] == L'\\';
}

bool HasRunningMawGram() {
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE) return false;
	PROCESSENTRY32W pe{};
	pe.dwSize = sizeof(pe);
	bool found = false;
	if (Process32FirstW(snap, &pe)) {
		do {
			if (_wcsicmp(pe.szExeFile, L"MawGram.exe") == 0) {
				found = true;
				break;
			}
		} while (Process32NextW(snap, &pe));
	}
	CloseHandle(snap);
	return found;
}

void KillRunningMawGram(const std::wstring &installDir) {
	// Wait gracefully first so silent auto-updates let MawGram flush tdata/config.
	for (int i = 0; i < 25 && HasRunningMawGram(); ++i) {
		Sleep(150);
	}
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE) return;
	PROCESSENTRY32W pe{};
	pe.dwSize = sizeof(pe);
	if (Process32FirstW(snap, &pe)) {
		do {
			const bool isMaw = (_wcsicmp(pe.szExeFile, L"MawGram.exe") == 0);
			const bool isBundledPy = (_wcsicmp(pe.szExeFile, L"pythonw.exe") == 0
				|| _wcsicmp(pe.szExeFile, L"python.exe") == 0)
				&& PathStartsWithDir(ProcessImagePath(pe.th32ProcessID), installDir);
			if (isMaw || isBundledPy) {
				if (HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID)) {
					TerminateProcess(h, 0);
					WaitForSingleObject(h, 2000);
					CloseHandle(h);
				}
			}
		} while (Process32NextW(snap, &pe));
	}
	CloseHandle(snap);
}

bool CopyStubOnly(const std::wstring &selfExe, const std::wstring &dstExe, uint64_t stubBytes) {
	std::ifstream in(fs::path(selfExe), std::ios::binary);
	std::ofstream out(fs::path(dstExe), std::ios::binary | std::ios::trunc);
	if (!in || !out) return false;
	std::vector<char> buf(64 * 1024);
	uint64_t rem = stubBytes;
	while (rem > 0 && in) {
		const auto chunk = static_cast<std::streamsize>(std::min<uint64_t>(buf.size(), rem));
		in.read(buf.data(), chunk);
		const auto got = in.gcount();
		if (got <= 0) break;
		out.write(buf.data(), got);
		rem -= uint64_t(got);
	}
	return rem == 0 && out.good();
}

bool CreateShortcutLnk(const std::wstring &lnkPath, const std::wstring &targetExe, const std::wstring &workDir, const std::wstring &desc) {
	IShellLinkW *psl = nullptr;
	if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&psl))) return false;
	psl->SetPath(targetExe.c_str());
	psl->SetWorkingDirectory(workDir.c_str());
	psl->SetDescription(desc.c_str());
	psl->SetIconLocation(targetExe.c_str(), 0);
	IPersistFile *ppf = nullptr;
	bool ok = false;
	if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, (void**)&ppf))) {
		ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
		ppf->Release();
	}
	psl->Release();
	return ok;
}

void RegisterUninstaller(const std::wstring &dir, const std::wstring &exePath, const std::wstring &uninstPath) {
	HKEY key = nullptr;
	const wchar_t *subKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{7D324782-E0D8-4A3C-BCF8-ECABD916542F}_is1";
	if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
		auto setStr = [&](const wchar_t *name, const std::wstring &val) {
			RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()), DWORD((val.size() + 1) * sizeof(wchar_t)));
		};
		setStr(L"DisplayName", L"MawGram");
		setStr(L"DisplayVersion", L"0.7.0");
		setStr(L"Publisher", L"MawGram");
		setStr(L"URLInfoAbout", L"https://github.com/mawwki/MawGram");
		setStr(L"InstallLocation", dir);
		setStr(L"DisplayIcon", exePath);
		setStr(L"UninstallString", L"\"" + uninstPath + L"\" --uninstall");
		DWORD one = 1;
		RegSetValueExW(key, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
		RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
		RegCloseKey(key);
	}
}

bool HasEmbeddedZip(const std::wstring &selfExe, ZipFooter &outFooter) {
	std::ifstream f(fs::path(selfExe), std::ios::binary | std::ios::ate);
	if (!f) return false;
	const auto sz = f.tellg();
	if (sz < static_cast<std::streamoff>(sizeof(ZipFooter))) return false;
	f.seekg(sz - static_cast<std::streamoff>(sizeof(ZipFooter)));
	f.read(reinterpret_cast<char*>(&outFooter), sizeof(ZipFooter));
	return std::memcmp(outFooter.magic, kZipMagic, 8) == 0
		&& outFooter.offset > 0
		&& outFooter.size > 22
		&& (outFooter.offset + outFooter.size + sizeof(ZipFooter) <= uint64_t(sz));
}

bool ExtractEmbeddedZip(
		const std::wstring &selfExe,
		const ZipFooter &footer,
		const std::wstring &destDir,
		std::function<void(float, const std::wstring&)> onProgress) {
	std::error_code ec;
	fs::create_directories(destDir, ec);
	const auto tmpZip = fs::temp_directory_path(ec) / L"mawgram_setup_payload.zip";

	onProgress(0.15f, L"Подготовка архива MawGram...");
	{
		std::ifstream in(fs::path(selfExe), std::ios::binary);
		std::ofstream out(tmpZip, std::ios::binary | std::ios::trunc);
		if (!in || !out) return false;
		in.seekg(static_cast<std::streamoff>(footer.offset));
		std::vector<char> buf(1024 * 1024);
		uint64_t left = footer.size;
		uint64_t copied = 0;
		while (left > 0) {
			const auto chunk = size_t(std::min<uint64_t>(left, buf.size()));
			in.read(buf.data(), chunk);
			if (in.gcount() <= 0) return false;
			out.write(buf.data(), in.gcount());
			copied += uint64_t(in.gcount());
			left -= uint64_t(in.gcount());
			onProgress(0.15f + 0.35f * (float(copied) / float(footer.size)), L"Извлечение пакета...");
		}
	}

	onProgress(0.55f, L"Распаковка файлов MawGram...");
	std::wstring cmd = L"tar.exe -xf \"" + tmpZip.wstring() + L"\" -C \"" + destDir + L"\"";
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION pi{};
	std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
	cmdBuf.push_back(L'\0');
	bool ok = false;
	if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		WaitForSingleObject(pi.hProcess, INFINITE);
		DWORD code = 1;
		GetExitCodeProcess(pi.hProcess, &code);
		ok = (code == 0);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
	}
	fs::remove(tmpZip, ec);
	return ok;
}

struct HitArea {
	RectF rect;
	std::function<void()> onClick;
};

class InstallerApp {
public:
	HINSTANCE hInst = nullptr;
	HWND hwnd = nullptr;
	float dpiScale = 1.f;
	std::unique_ptr<Bitmap> logoBmp;
	BackdropLayers backdrop;

	bool demoMode = false;
	bool silentMode = false;
	bool uninstallMode = false;
	bool closeApps = false;
	bool restartApps = false;

	int step = 0; // 0: Welcome, 1: Options, 2: Installing, 3: Done
	SpringVal stepAnim;
	std::wstring installDir = DefaultInstallDir();
	std::wstring dirWarning;

	struct ToggleOpt {
		const wchar_t *title;
		const wchar_t *sub;
		bool on = true;
		SpringVal anim;
	};
	std::array<ToggleOpt, 4> toggles = {{
		{ L"Ярлык на рабочем столе", L"Быстрый запуск MawGram с рабочего стола", true, {} },
		{ L"Ярлык в меню «Пуск»",    L"Добавить MawGram в список приложений",   true, {} },
		{ L"Включить tg-ws-proxy",   L"Встроенный WebSocket-обход блокировок",  true, {} },
		{ L"Функции AyuGram",        L"Режим призрака и история удалённых",     false, {} },
	}};
	bool launchAfter = true;
	SpringVal launchAnim;

	std::mutex progMtx;
	float rawProgress = 0.f;
	std::wstring statusText = L"Подготовка к установке...";
	bool installDone = false;
	bool installFailed = false;
	std::wstring errorText;
	std::thread worker;

	float smoothProgress = 0.f;
	float timeSec = 0.f;
	SpringVal primaryHover;
	PointF mousePos = { -1000.f, -1000.f };
	std::vector<HitArea> hits;
	std::chrono::steady_clock::time_point lastTick = std::chrono::steady_clock::now();

	HDC memDC = nullptr;
	HBITMAP memBmp = nullptr;
	int bufW = 0;
	int bufH = 0;

	void init() {
		backdrop = BuildMawGramBackdrop(kLogicalW, kLogicalH);
		for (auto &t : toggles) t.anim.snap(t.on ? 1.f : 0.f);
		launchAnim.snap(launchAfter ? 1.f : 0.f);
		stepAnim.snap(0.f);
		primaryHover.snap(0.f);
	}

	void goToStep(int s) {
		step = std::clamp(s, 0, 3);
		stepAnim.target = float(step);
		if (step == 2) startInstall();
	}

	void browseFolder() {
		IFileDialog *pfd = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd)))) {
			DWORD opts = 0;
			pfd->GetOptions(&opts);
			pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
			pfd->SetTitle(L"Выберите папку для установки MawGram");
			if (SUCCEEDED(pfd->Show(hwnd))) {
				IShellItem *psi = nullptr;
				if (SUCCEEDED(pfd->GetResult(&psi))) {
					PWSTR path = nullptr;
					if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
						std::wstring chosen = path;
						CoTaskMemFree(path);
						if (!chosen.empty()) {
							if (IsForbiddenTelegramDir(chosen)) {
								dirWarning = L"Нельзя устанавливать поверх официального Telegram Desktop";
							} else {
								dirWarning.clear();
								installDir = chosen;
							}
						}
					}
					psi->Release();
				}
			}
			pfd->Release();
		}
	}

	void setProgress(float p, const std::wstring &txt) {
		std::lock_guard<std::mutex> lk(progMtx);
		rawProgress = std::clamp(p, 0.f, 1.f);
		statusText = txt;
	}

	void startInstall() {
		if (worker.joinable()) worker.join();
		installDone = false;
		installFailed = false;
		errorText.clear();
		smoothProgress = 0.f;
		setProgress(0.02f, L"Подготовка файлов...");

		worker = std::thread([this] {
			if (demoMode) {
				struct Stage { float p; const wchar_t *msg; int ms; };
				const Stage stages[] = {
					{ 0.16f, L"Проверка папки и прав доступа...",           500 },
					{ 0.38f, L"Распаковка MawGram.exe и модулей ANGLE...",  800 },
					{ 0.62f, L"Настройка Glass + MD3E и GPU-обоев...",      750 },
					{ 0.82f, L"Подготовка Python-плагинов и tg-ws-proxy...", 650 },
					{ 0.95f, L"Создание ярлыков и регистрация в Windows...", 550 },
					{ 1.00f, L"MawGram готов к работе!",                    350 },
				};
				for (const auto &st : stages) {
					setProgress(st.p, st.msg);
					Sleep(st.ms);
				}
				std::lock_guard<std::mutex> lk(progMtx);
				installDone = true;
				return;
			}

			CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			if (closeApps || silentMode) {
				setProgress(0.06f, L"Закрытие запущенного MawGram...");
				KillRunningMawGram(installDir);
				Sleep(250);
			}

			wchar_t selfPath[MAX_PATH]{};
			GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
			ZipFooter footer{};
			const bool hasZip = HasEmbeddedZip(selfPath, footer);
			bool extracted = false;
			if (hasZip) {
				extracted = ExtractEmbeddedZip(selfPath, footer, installDir, [this](float p, const std::wstring &m) {
					setProgress(p, m);
				});
			} else {
				const auto srcExe = fs::path(selfPath).parent_path() / L"MawGram.exe";
				std::error_code ec;
				fs::create_directories(installDir, ec);
				if (fs::exists(srcExe)) {
					setProgress(0.45f, L"Копирование MawGram.exe...");
					fs::copy_file(srcExe, fs::path(installDir) / L"MawGram.exe", fs::copy_options::overwrite_existing, ec);
					extracted = !ec;
				}
			}

			if (!extracted) {
				std::lock_guard<std::mutex> lk(progMtx);
				installFailed = true;
				errorText = L"Архив установки не встроен в этот exe (запустите с --demo для предпросмотра).";
				statusText = L"Ошибка установки";
				CoUninitialize();
				return;
			}

			setProgress(0.86f, L"Применение параметров...");
			if (!silentMode) {
				std::error_code cfgEc;
				const auto tdataDir = fs::path(installDir) / L"tdata";
				const auto cfgPath = tdataDir / L"extera.json";
				if (!fs::exists(cfgPath, cfgEc)) {
					fs::create_directories(tdataDir, cfgEc);
					std::ofstream cf(cfgPath, std::ios::binary | std::ios::trunc);
					if (cf) {
						const char *wsOn = toggles[2].on ? "true" : "false";
						const char *ayuOn = toggles[3].on ? "true" : "false";
						cf << "{\n"
						   << "  \"ws_proxy\": " << wsOn << ",\n"
						   << "  \"maw_migrated_ws_proxy_06\": true,\n"
						   << "  \"ayu_features\": " << ayuOn << ",\n"
						   << "  \"ayu_keep_deleted\": " << ayuOn << "\n"
						   << "}\n";
					}
				}
			}

			setProgress(0.94f, L"Создание ярлыков...");
			const auto exePath = (fs::path(installDir) / L"MawGram.exe").wstring();
			const auto uninstPath = (fs::path(installDir) / L"unins000.exe").wstring();
			std::error_code ec;
			if (!hasZip || !CopyStubOnly(selfPath, uninstPath, footer.offset)) {
				fs::copy_file(selfPath, uninstPath, fs::copy_options::overwrite_existing, ec);
			}
			RegisterUninstaller(installDir, exePath, uninstPath);

			if (toggles[0].on) {
				wchar_t desk[MAX_PATH]{};
				if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk))) {
					CreateShortcutLnk(std::wstring(desk) + L"\\MawGram.lnk", exePath, installDir, L"MawGram");
				}
			}
			if (toggles[1].on) {
				wchar_t startMenu[MAX_PATH]{};
				if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, startMenu))) {
					const auto grp = fs::path(startMenu) / L"MawGram";
					fs::create_directories(grp, ec);
					CreateShortcutLnk((grp / L"MawGram.lnk").wstring(), exePath, installDir, L"MawGram");
				}
			}

			setProgress(1.0f, L"MawGram готов к работе!");
			{
				std::lock_guard<std::mutex> lk(progMtx);
				installDone = true;
			}
			CoUninitialize();
		});
	}

	void launchInstalledOrClose() {
		if (!demoMode && launchAfter) {
			const auto exePath = (fs::path(installDir) / L"MawGram.exe").wstring();
			ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, installDir.c_str(), SW_SHOWNORMAL);
		}
		PostMessageW(hwnd, WM_CLOSE, 0, 0);
	}

	void ensureBuffer(int w, int h) {
		if (memDC && bufW == w && bufH == h) return;
		if (memBmp) { DeleteObject(memBmp); memBmp = nullptr; }
		if (!memDC) memDC = CreateCompatibleDC(nullptr);
		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = w;
		bmi.bmiHeader.biHeight = -h;
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		void *bits = nullptr;
		memBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
		SelectObject(memDC, memBmp);
		bufW = w;
		bufH = h;
	}

	void tick() {
		const auto now = std::chrono::steady_clock::now();
		const float dt = std::clamp(std::chrono::duration<float>(now - lastTick).count(), 0.001f, 0.05f);
		lastTick = now;
		timeSec += dt;

		stepAnim.step(dt);
		primaryHover.step(dt);
		for (auto &t : toggles) t.anim.step(dt);
		launchAnim.step(dt);

		if (step == 2) {
			float targetP = 0.f;
			bool done = false;
			{
				std::lock_guard<std::mutex> lk(progMtx);
				targetP = rawProgress;
				done = installDone;
			}
			smoothProgress += (targetP - smoothProgress) * (1.f - std::exp(-dt * 6.5f));
			if (done && smoothProgress > 0.985f) {
				smoothProgress = 1.f;
				goToStep(3);
			}
		}
		InvalidateRect(hwnd, nullptr, FALSE);
	}

	// Seamless Frosted Glass surface (zero seam lines, real Gaussian blur + warm MawGram tint)
	void drawGlassPanel(Graphics &g, const RectF &r, float rad, BYTE alphaTop = 148, BYTE alphaBot = 178) {
		GraphicsPath path;
		AddRoundedRect(path, r, rad);
		auto st = g.Save();
		g.SetClip(&path);

		if (backdrop.blurred) {
			const float sx = float(backdrop.blurred->GetWidth()) / float(kLogicalW);
			const float sy = float(backdrop.blurred->GetHeight()) / float(kLogicalH);
			g.DrawImage(
				backdrop.blurred.get(),
				r,
				r.X * sx, r.Y * sy, r.Width * sx, r.Height * sy,
				UnitPixel);
		}

		LinearGradientBrush tint(
			PointF(r.X, r.Y),
			PointF(r.X, r.Y + r.Height),
			Color(alphaTop, 24, 20, 23),
			Color(alphaBot, 16, 13, 15));
		g.FillRectangle(&tint, r);
		g.Restore(st);

		// Subtle soft glass edge
		Pen rim(Color(34, 245, 234, 238), 1.f);
		g.DrawPath(&rim, &path);
	}

	void drawPrimaryButton(Graphics &g, const RectF &r, const wchar_t *label, const FontFamily *ff) {
		const bool hov = r.Contains(mousePos);
		primaryHover.target = hov ? 1.f : 0.f;
		const float m = std::clamp(primaryHover.value, 0.f, 1.f);
		const float rad = r.Height * (0.34f + 0.16f * m); // MD3E squircle -> pill morph

		GraphicsPath path;
		AddRoundedRect(path, r, rad);
		SolidBrush fill(hov
			? Color(255, kAccHiR, kAccHiG, kAccHiB)
			: Color(255, kAccR, kAccG, kAccB));
		g.FillPath(&fill, &path);

		Font font(ff, 13.5f, FontStyleBold, UnitPixel);
		SolidBrush txtBr(Color(255, kOnAccR, kOnAccG, kOnAccB));
		StringFormat sf;
		sf.SetAlignment(StringAlignmentCenter);
		sf.SetLineAlignment(StringAlignmentCenter);
		g.DrawString(label, -1, &font, r, &sf, &txtBr);
	}

	void drawSecondaryPill(Graphics &g, const RectF &r, const wchar_t *label, const FontFamily *ff) {
		const bool hov = r.Contains(mousePos);
		GraphicsPath path;
		AddRoundedRect(path, r, r.Height * 0.5f);
		SolidBrush fill(hov ? Color(175, 58, 49, 53) : Color(128, 42, 36, 39));
		g.FillPath(&fill, &path);

		Font font(ff, 13.f, FontStyleBold, UnitPixel);
		SolidBrush txtBr(Color(hov ? 255 : 230, 246, 238, 241));
		StringFormat sf;
		sf.SetAlignment(StringAlignmentCenter);
		sf.SetLineAlignment(StringAlignmentCenter);
		g.DrawString(label, -1, &font, r, &sf, &txtBr);
	}

	// Clean MD3E grouped row (NO 1px borders, warm MawGram tonal surface!)
	void drawGroupedRow(
			Graphics &g,
			const RectF &r,
			bool first,
			bool last,
			const wchar_t *title,
			const wchar_t *sub,
			float animVal,
			const FontFamily *ff,
			std::function<void()> onClick) {
		const bool hov = r.Contains(mousePos);
		const float topR = first ? 16.f : 5.f;
		const float botR = last ? 16.f : 5.f;

		GraphicsPath card;
		AddRoundedRect(card, r, topR, topR, botR, botR);
		SolidBrush bgBr(hov ? Color(165, 54, 46, 50) : Color(130, 38, 32, 35));
		g.FillPath(&bgBr, &card);

		Font tf(ff, 13.f, FontStyleBold, UnitPixel);
		Font sfFont(ff, 11.f, FontStyleRegular, UnitPixel);
		StringFormat sf;
		sf.SetAlignment(StringAlignmentNear);
		sf.SetLineAlignment(StringAlignmentCenter);

		SolidBrush titleBr(Color(248, 248, 244, 246));
		SolidBrush subBr(Color(170, 212, 200, 205));
		g.DrawString(title, -1, &tf, RectF(r.X + 15.f, r.Y + 6.f, r.Width - 78.f, 19.f), &sf, &titleBr);
		g.DrawString(sub, -1, &sfFont, RectF(r.X + 15.f, r.Y + 25.f, r.Width - 78.f, 15.f), &sf, &subBr);

		// MD3E spring toggle in MawGram #A6979C
		const float p = std::clamp(animVal, 0.f, 1.f);
		const RectF trackR(r.X + r.Width - 58.f, r.Y + (r.Height - 24.f) * 0.5f, 44.f, 24.f);
		GraphicsPath trackP;
		AddRoundedRect(trackP, trackR, 12.f);
		const BYTE tr = BYTE(46 + (kAccR - 46) * p);
		const BYTE tg = BYTE(40 + (kAccG - 40) * p);
		const BYTE tb = BYTE(43 + (kAccB - 43) * p);
		SolidBrush trBr(Color(235, tr, tg, tb));
		g.FillPath(&trBr, &trackP);
		if (p < 0.9f) {
			Pen offPen(Color(BYTE(95 * (1.f - p)), 190, 175, 182), 1.3f);
			g.DrawPath(&offPen, &trackP);
		}

		const float squish = std::min(std::fabs(animVal - p) * 2.2f, 0.16f);
		const float thumbR = 6.8f + 2.4f * p;
		const float tx = (trackR.X + 12.f) + (trackR.Width - 24.f) * p;
		const float ty = trackR.Y + trackR.Height * 0.5f;
		const float rx = thumbR * (1.f + squish);
		const float ry = thumbR * (1.f - squish * 0.45f);
		SolidBrush thumbBr(p > 0.5f ? Color(255, kOnAccR, kOnAccG, kOnAccB) : Color(210, 196, 184, 190));
		g.FillEllipse(&thumbBr, tx - rx, ty - ry, rx * 2.f, ry * 2.f);

		if (p > 0.65f) {
			Pen chk(Color(BYTE(255 * ((p - 0.65f) / 0.35f)), kAccHiR, kAccHiG, kAccHiB), 1.8f);
			chk.SetStartCap(LineCapRound); chk.SetEndCap(LineCapRound); chk.SetLineJoin(LineJoinRound);
			PointF pts[3] = { { tx - 3.2f, ty + 0.2f }, { tx - 0.7f, ty + 2.6f }, { tx + 3.4f, ty - 2.4f } };
			g.DrawLines(&chk, pts, 3);
		}

		hits.push_back({ r, std::move(onClick) });
	}

	// Authentic MawGram MD3E Squiggly Progress Bar (#A6979C)
	void drawSquigglyProgress(Graphics &g, const RectF &r, float progress) {
		progress = std::clamp(progress, 0.f, 1.f);
		const float cy = r.Y + r.Height * 0.5f;
		const float leftX = r.X + 4.f;
		const float rightX = r.X + r.Width - 4.f;
		const float trackW = std::max(1.f, rightX - leftX);
		const float activeX = leftX + trackW * progress;

		if (activeX + 10.f < rightX) {
			Pen inactivePen(Color(95, 198, 184, 190), 4.5f);
			inactivePen.SetStartCap(LineCapRound);
			inactivePen.SetEndCap(LineCapRound);
			g.DrawLine(&inactivePen, activeX + 10.f, cy, rightX, cy);
		}

		// End-cap dot (MD3E signature)
		SolidBrush dotBr(Color(225, kAccR, kAccG, kAccB));
		g.FillEllipse(&dotBr, rightX - 2.8f, cy - 2.8f, 5.6f, 5.6f);

		if (activeX > leftX + 4.f) {
			const float segEnd = std::max(leftX + 2.f, activeX - 7.f);
			const float len = segEnd - leftX;
			const int steps = std::max(14, int(len / 2.2f));
			const float amp = 4.2f * std::min(1.f, progress * 8.f) * (1.f - std::max(0.f, (progress - 0.96f) / 0.04f));
			const float phase = timeSec * 5.4f;

			std::vector<PointF> pts;
			pts.reserve(steps + 1);
			for (int i = 0; i <= steps; ++i) {
				const float x = leftX + (len * i) / float(steps);
				const float taper = std::min(1.f, std::min((x - leftX) / 14.f, (segEnd - x) / 14.f));
				pts.emplace_back(x, cy + std::sin(x * 0.21f - phase) * amp * taper);
			}

			Pen wavePen(Color(255, kAccHiR, kAccHiG, kAccHiB), 4.5f);
			wavePen.SetStartCap(LineCapRound); wavePen.SetEndCap(LineCapRound); wavePen.SetLineJoin(LineJoinRound);
			g.DrawLines(&wavePen, pts.data(), int(pts.size()));
		}

		// Vertical MD3E pill handle
		GraphicsPath handleP;
		AddRoundedRect(handleP, RectF(activeX - 3.f, cy - 11.f, 6.f, 22.f), 3.f);
		SolidBrush handleBr(Color(255, 245, 238, 241));
		g.FillPath(&handleBr, &handleP);
	}

	void paint(HDC targetDC) {
		RECT rc{};
		GetClientRect(hwnd, &rc);
		const int pxW = std::max(1, int(rc.right - rc.left));
		const int pxH = std::max(1, int(rc.bottom - rc.top));
		ensureBuffer(pxW, pxH);

		hits.clear();
		Graphics g(memDC);
		g.SetSmoothingMode(SmoothingModeAntiAlias);
		g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
		g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
		g.ScaleTransform(dpiScale, dpiScale);

		const float W = float(kLogicalW);
		const float H = float(kLogicalH);

		// 1. MawGram #A6979C Studio Ribbons full-bleed backdrop
		if (backdrop.crisp) {
			g.DrawImage(backdrop.crisp.get(), RectF(0.f, 0.f, W, H));
		}

		// 2. Subtle warm MD3E drifting organic shapes in background
		{
			GraphicsPath blob;
			AddOrganicBlob(blob,
				W - 60.f + 9.f * std::sin(timeSec * 0.42f),
				68.f + 7.f * std::cos(timeSec * 0.36f),
				120.f, 5, 0.14f, 0.05f, 18.f + timeSec * 6.f);
			SolidBrush b1(Color(26, kAccHiR, kAccHiG, kAccHiB));
			g.FillPath(&b1, &blob);

			GraphicsPath cookie;
			AddScallopedCookie(cookie,
				56.f + 6.f * std::cos(timeSec * 0.35f),
				H - 52.f + 8.f * std::sin(timeSec * 0.45f),
				96.f, 10, 0.08f, 10.f + timeSec * 5.f);
			SolidBrush b2(Color(24, kAccR, kAccG, kAccB));
			g.FillPath(&b2, &cookie);
		}

		FontFamily ffDisp(L"Segoe UI Variable Display");
		FontFamily ffText(L"Segoe UI Variable Text");
		FontFamily ffFallback(L"Segoe UI");
		const auto *fDisp = ffDisp.IsAvailable() ? &ffDisp : &ffFallback;
		const auto *fText = ffText.IsAvailable() ? &ffText : &ffFallback;

		StringFormat sfCenter;
		sfCenter.SetAlignment(StringAlignmentCenter);
		sfCenter.SetLineAlignment(StringAlignmentCenter);
		StringFormat sfLeft;
		sfLeft.SetAlignment(StringAlignmentNear);
		sfLeft.SetLineAlignment(StringAlignmentCenter);

		// 3. Clean 2-column Glass layout (Left sidebar 236px + Right content panel 484px)
		const RectF sideCard(16.f, 16.f, 232.f, H - 32.f);
		const RectF mainCard(260.f, 16.f, W - 276.f, H - 32.f);
		drawGlassPanel(g, sideCard, 22.f, 152, 184);
		drawGlassPanel(g, mainCard, 22.f, 162, 194);

		// --- LEFT SIDEBAR: MawGram Brand + Clean 4-step rail ---
		{
			const float sx = sideCard.X + 22.f;
			const float sy = sideCard.Y + 26.f;

			// Clean squircle logo (NO clashing bumpy halo behind square!)
			if (logoBmp) {
				GraphicsPath lc;
				AddRoundedRect(lc, RectF(sx, sy, 52.f, 52.f), 15.f);
				auto st = g.Save();
				g.SetClip(&lc);
				g.DrawImage(logoBmp.get(), RectF(sx, sy, 52.f, 52.f));
				g.Restore(st);
			}

			Font bName(fDisp, 19.f, FontStyleBold, UnitPixel);
			SolidBrush bBr(Color(250, 248, 244, 246));
			g.DrawString(L"MawGram", -1, &bName, RectF(sx + 64.f, sy + 4.f, 130.f, 24.f), &sfLeft, &bBr);

			Font bVer(fText, 11.5f, FontStyleRegular, UnitPixel);
			SolidBrush vBr(Color(180, kAccHiR, kAccHiG, kAccHiB));
			g.DrawString(demoMode ? L"0.7.0 · Демо" : L"Версия 0.7.0", -1, &bVer, RectF(sx + 64.f, sy + 28.f, 130.f, 18.f), &sfLeft, &vBr);

			// 4-step vertical rail
			const wchar_t *stepLabels[4] = {
				L"Начало",
				L"Параметры",
				L"Установка",
				L"Готово",
			};
			const float railTop = sideCard.Y + 114.f;
			const float rowH = 44.f;
			const float rowGap = 6.f;

			// Smooth spring active indicator pill
			const float pillY = railTop + stepAnim.value * (rowH + rowGap);
			GraphicsPath actPill;
			AddRoundedRect(actPill, RectF(sideCard.X + 12.f, pillY, sideCard.Width - 24.f, rowH), 14.f);
			SolidBrush actBr(Color(62, kAccR, kAccG, kAccB));
			g.FillPath(&actBr, &actPill);

			Font stFont(fText, 13.f, FontStyleBold, UnitPixel);
			Font stDimFont(fText, 13.f, FontStyleRegular, UnitPixel);
			Font numFont(fDisp, 11.f, FontStyleBold, UnitPixel);

			for (int i = 0; i < 4; ++i) {
				const float ry = railTop + i * (rowH + rowGap);
				const bool active = (i == step);
				const bool done = (i < step);

				const RectF dotR(sx, ry + 11.f, 22.f, 22.f);
				if (active || done) {
					GraphicsPath cp;
					AddScallopedCookie(cp, dotR.X + 11.f, dotR.Y + 11.f, 11.5f, 10, 0.08f, active ? timeSec * 18.f : 0.f);
					SolidBrush cb(Color(255, kAccR, kAccG, kAccB));
					g.FillPath(&cb, &cp);
					if (done) {
						Pen chk(Color(255, kOnAccR, kOnAccG, kOnAccB), 1.8f);
						chk.SetStartCap(LineCapRound); chk.SetEndCap(LineCapRound); chk.SetLineJoin(LineJoinRound);
						PointF pts[3] = { { dotR.X + 6.5f, dotR.Y + 11.f }, { dotR.X + 9.8f, dotR.Y + 14.2f }, { dotR.X + 15.5f, dotR.Y + 7.8f } };
						g.DrawLines(&chk, pts, 3);
					} else {
						SolidBrush nb(Color(255, kOnAccR, kOnAccG, kOnAccB));
						const auto nStr = std::to_wstring(i + 1);
						g.DrawString(nStr.c_str(), -1, &numFont, dotR, &sfCenter, &nb);
					}
				} else {
					SolidBrush db(Color(55, 255, 245, 248));
					g.FillEllipse(&db, dotR);
					SolidBrush nb(Color(165, 232, 222, 226));
					const auto nStr = std::to_wstring(i + 1);
					g.DrawString(nStr.c_str(), -1, &numFont, dotR, &sfCenter, &nb);
				}

				SolidBrush lb(active ? Color(252, 248, 244, 246) : Color(done ? 210 : 135, 225, 214, 219));
				g.DrawString(stepLabels[i], -1, active ? &stFont : &stDimFont, RectF(sx + 32.f, ry, 155.f, rowH), &sfLeft, &lb);
			}

			// Footer caption in sidebar
			Font ft(fText, 11.f, FontStyleRegular, UnitPixel);
			SolidBrush ftBr(Color(125, 215, 204, 209));
			g.DrawString(L"Glass + MD3E · Windows x64", -1, &ft, RectF(sx, sideCard.Y + sideCard.Height - 36.f, 190.f, 20.f), &sfLeft, &ftBr);
		}

		// --- TOP-RIGHT WINDOW CONTROLS inside mainCard ---
		{
			const RectF minR(mainCard.X + mainCard.Width - 74.f, mainCard.Y + 14.f, 26.f, 26.f);
			const RectF clsR(mainCard.X + mainCard.Width - 40.f, mainCard.Y + 14.f, 26.f, 26.f);
			SolidBrush minBr(Color(minR.Contains(mousePos) ? 62 : 24, 255, 245, 248));
			g.FillEllipse(&minBr, minR);
			Pen minPen(Color(225, 248, 242, 245), 1.5f);
			g.DrawLine(&minPen, minR.X + 8.5f, minR.Y + 13.f, minR.X + 17.5f, minR.Y + 13.f);
			hits.push_back({ minR, [this] { ShowWindow(hwnd, SW_MINIMIZE); } });

			SolidBrush clsBr(clsR.Contains(mousePos) ? Color(215, 218, 72, 82) : Color(24, 255, 245, 248));
			g.FillEllipse(&clsBr, clsR);
			Pen clsPen(Color(235, 248, 242, 245), 1.5f);
			g.DrawLine(&clsPen, clsR.X + 9.f, clsR.Y + 9.f, clsR.X + 17.f, clsR.Y + 17.f);
			g.DrawLine(&clsPen, clsR.X + 17.f, clsR.Y + 9.f, clsR.X + 9.f, clsR.Y + 17.f);
			hits.push_back({ clsR, [this] { PostMessageW(hwnd, WM_CLOSE, 0, 0); } });
		}

		// --- RIGHT MAIN PANEL CONTENT ---
		const float cx = mainCard.X + 30.f;
		const float cy = mainCard.Y + 34.f;
		const float cw = mainCard.Width - 60.f;
		const float ch = mainCard.Height - 62.f;

		if (step == 0) {
			Font h1(fDisp, 25.f, FontStyleBold, UnitPixel);
			SolidBrush h1Br(Color(255, 250, 246, 248));
			g.DrawString(L"Установка MawGram", -1, &h1, RectF(cx, cy + 12.f, cw - 60.f, 34.f), &sfLeft, &h1Br);

			Font sub(fText, 13.5f, FontStyleRegular, UnitPixel);
			SolidBrush subBr(Color(195, 224, 214, 218));
			StringFormat sfWrap;
			sfWrap.SetAlignment(StringAlignmentNear);
			sfWrap.SetLineAlignment(StringAlignmentNear);
			g.DrawString(
				L"Быстрый клиент Telegram в стиле Glass + Material 3 Expressive с живыми GPU-обоями, Python-плагинами и встроенным tg-ws-proxy.",
				-1, &sub, RectF(cx, cy + 56.f, cw, 56.f), &sfWrap, &subBr);

			// Clean 2-row MD3E grouped info card
			const RectF info1(cx, cy + 130.f, cw, 52.f);
			const RectF info2(cx, cy + 186.f, cw, 52.f);
			GraphicsPath ip1, ip2;
			AddRoundedRect(ip1, info1, 16.f, 16.f, 5.f, 5.f);
			AddRoundedRect(ip2, info2, 5.f, 5.f, 16.f, 16.f);
			SolidBrush iBg(Color(130, 38, 32, 35));
			g.FillPath(&iBg, &ip1);
			g.FillPath(&iBg, &ip2);

			Font lblF(fText, 11.f, FontStyleRegular, UnitPixel);
			Font valF(fText, 12.5f, FontStyleBold, UnitPixel);
			SolidBrush lblBr(Color(165, 210, 198, 204));
			SolidBrush valBr(Color(242, 246, 241, 243));
			StringFormat sfPath;
			sfPath.SetAlignment(StringAlignmentNear);
			sfPath.SetLineAlignment(StringAlignmentCenter);
			sfPath.SetTrimming(StringTrimmingEllipsisPath);
			sfPath.SetFormatFlags(StringFormatFlagsNoWrap);

			g.DrawString(L"Папка установки", -1, &lblF, RectF(info1.X + 16.f, info1.Y + 8.f, cw - 32.f, 16.f), &sfLeft, &lblBr);
			g.DrawString(installDir.c_str(), -1, &valF, RectF(info1.X + 16.f, info1.Y + 26.f, cw - 32.f, 18.f), &sfPath, &valBr);

			g.DrawString(L"Компоненты по умолчанию", -1, &lblF, RectF(info2.X + 16.f, info2.Y + 8.f, cw - 32.f, 16.f), &sfLeft, &lblBr);
			g.DrawString(L"MawGram x64 · tg-ws-proxy · Ярлыки", -1, &valF, RectF(info2.X + 16.f, info2.Y + 26.f, cw - 32.f, 18.f), &sfLeft, &valBr);

			// Bottom action bar: Настроить | Далее →
			const RectF instBtn(cx + cw - 208.f, cy + ch - 44.f, 208.f, 44.f);
			drawPrimaryButton(g, instBtn, L"Далее  →", fDisp);
			hits.push_back({ instBtn, [this] { goToStep(1); } });

		} else if (step == 1) {
			Font h2(fDisp, 21.f, FontStyleBold, UnitPixel);
			SolidBrush h2Br(Color(255, 250, 246, 248));
			g.DrawString(L"Параметры установки", -1, &h2, RectF(cx, cy + 4.f, cw - 70.f, 28.f), &sfLeft, &h2Br);

			// Path pill with embedded Browse button
			const RectF pathBar(cx, cy + 44.f, cw, 42.f);
			GraphicsPath pbP;
			AddRoundedRect(pbP, pathBar, 14.f);
			SolidBrush pbBg(Color(135, 38, 32, 35));
			g.FillPath(&pbBg, &pbP);

			Font pf(fText, 12.f, FontStyleRegular, UnitPixel);
			SolidBrush pfBr(Color(238, 244, 238, 241));
			StringFormat sfPath;
			sfPath.SetAlignment(StringAlignmentNear);
			sfPath.SetLineAlignment(StringAlignmentCenter);
			sfPath.SetTrimming(StringTrimmingEllipsisPath);
			sfPath.SetFormatFlags(StringFormatFlagsNoWrap);
			g.DrawString(installDir.c_str(), -1, &pf, RectF(pathBar.X + 14.f, pathBar.Y, pathBar.Width - 106.f, pathBar.Height), &sfPath, &pfBr);

			const RectF browseBtn(pathBar.X + pathBar.Width - 88.f, pathBar.Y + 5.f, 82.f, 32.f);
			drawSecondaryPill(g, browseBtn, L"Обзор", fText);
			hits.push_back({ browseBtn, [this] { browseFolder(); } });

			if (!dirWarning.empty()) {
				Font wf(fText, 11.f, FontStyleBold, UnitPixel);
				SolidBrush wfBr(Color(245, 255, 130, 128));
				g.DrawString(dirWarning.c_str(), -1, &wf, RectF(cx + 2.f, cy + 88.f, cw, 16.f), &sfLeft, &wfBr);
			}

			float ty = cy + 102.f;
			for (size_t i = 0; i < toggles.size(); ++i) {
				const RectF tr(cx, ty, cw, 46.f);
				drawGroupedRow(
					g, tr, i == 0, i + 1 == toggles.size(),
					toggles[i].title, toggles[i].sub, toggles[i].anim.value, fText,
					[this, i] {
						toggles[i].on = !toggles[i].on;
						toggles[i].anim.target = toggles[i].on ? 1.f : 0.f;
					});
				ty += 50.f;
			}

			const RectF backBtn(cx, cy + ch - 42.f, 116.f, 42.f);
			drawSecondaryPill(g, backBtn, L"←  Назад", fText);
			hits.push_back({ backBtn, [this] { goToStep(0); } });

			const RectF instBtn(cx + cw - 196.f, cy + ch - 42.f, 196.f, 42.f);
			drawPrimaryButton(g, instBtn, L"Установить", fDisp);
			hits.push_back({ instBtn, [this] {
				if (IsForbiddenTelegramDir(installDir)) {
					dirWarning = L"Выберите отдельную папку для MawGram";
				} else {
					goToStep(2);
				}
			} });

		} else if (step == 2) {
			std::wstring curStatus;
			bool failed = false;
			std::wstring err;
			{
				std::lock_guard<std::mutex> lk(progMtx);
				curStatus = statusText;
				failed = installFailed;
				err = errorText;
			}

			Font h2(fDisp, 22.f, FontStyleBold, UnitPixel);
			SolidBrush h2Br(Color(255, 250, 246, 248));
			g.DrawString(failed ? L"Ошибка установки" : L"Установка MawGram", -1, &h2, RectF(cx, cy + 12.f, cw - 60.f, 30.f), &sfLeft, &h2Br);

			Font stFont(fText, 13.f, FontStyleRegular, UnitPixel);
			SolidBrush stBr(failed ? Color(245, 255, 145, 140) : Color(190, 220, 210, 215));
			g.DrawString((failed ? err : curStatus).c_str(), -1, &stFont, RectF(cx, cy + 48.f, cw, 24.f), &sfLeft, &stBr);

			// Clean large percentage + MD3E Squiggly Progress Bar
			const auto pctText = std::to_wstring(int(std::round(smoothProgress * 100.f))) + L"%";
			Font bigPct(fDisp, 48.f, FontStyleBold, UnitPixel);
			SolidBrush pctBr(Color(255, kAccHiR, kAccHiG, kAccHiB));
			g.DrawString(pctText.c_str(), -1, &bigPct, RectF(cx, cy + 114.f, cw, 58.f), &sfLeft, &pctBr);

			const RectF progR(cx, cy + 188.f, cw, 34.f);
			drawSquigglyProgress(g, progR, smoothProgress);

			Font hintF(fText, 11.5f, FontStyleRegular, UnitPixel);
			SolidBrush hintBr(Color(150, 210, 198, 204));
			g.DrawString(L"Пожалуйста, подождите — это займёт несколько секунд", -1, &hintF, RectF(cx, cy + 236.f, cw, 20.f), &sfLeft, &hintBr);

			if (failed) {
				const RectF retryBtn(cx, cy + ch - 42.f, 150.f, 42.f);
				drawSecondaryPill(g, retryBtn, L"←  Назад", fText);
				hits.push_back({ retryBtn, [this] { goToStep(1); } });
			}

		} else {
			// Step 3: Done!
			GraphicsPath okC;
			AddScallopedCookie(okC, cx + 28.f, cy + 42.f, 28.f, 12, 0.085f, timeSec * 10.f);
			SolidBrush okBr(Color(255, kAccR, kAccG, kAccB));
			g.FillPath(&okBr, &okC);

			Pen chk(Color(255, kOnAccR, kOnAccG, kOnAccB), 3.2f);
			chk.SetStartCap(LineCapRound); chk.SetEndCap(LineCapRound); chk.SetLineJoin(LineJoinRound);
			PointF pts[3] = { { cx + 19.f, cy + 42.f }, { cx + 25.5f, cy + 48.5f }, { cx + 38.f, cy + 35.5f } };
			g.DrawLines(&chk, pts, 3);

			Font h1(fDisp, 24.f, FontStyleBold, UnitPixel);
			SolidBrush h1Br(Color(255, 250, 246, 248));
			g.DrawString(L"MawGram установлен", -1, &h1, RectF(cx + 70.f, cy + 18.f, cw - 120.f, 30.f), &sfLeft, &h1Br);

			Font sub(fText, 12.5f, FontStyleRegular, UnitPixel);
			SolidBrush subBr(Color(185, 220, 210, 215));
			const std::wstring msg = demoMode
				? L"Демонстрация завершена — можно повторить"
				: installDir;
			StringFormat sfPath;
			sfPath.SetAlignment(StringAlignmentNear);
			sfPath.SetLineAlignment(StringAlignmentCenter);
			sfPath.SetTrimming(StringTrimmingEllipsisPath);
			sfPath.SetFormatFlags(StringFormatFlagsNoWrap);
			g.DrawString(msg.c_str(), -1, &sub, RectF(cx + 70.f, cy + 48.f, cw - 90.f, 20.f), &sfPath, &subBr);

			const RectF launchRow(cx, cy + 120.f, cw, 50.f);
			drawGroupedRow(
				g, launchRow, true, true,
				L"Запустить MawGram сразу",
				L"Откроется мастер быстрой настройки клиента",
				launchAnim.value, fText,
				[this] {
					launchAfter = !launchAfter;
					launchAnim.target = launchAfter ? 1.f : 0.f;
				});

			if (demoMode) {
				const RectF replayBtn(cx, cy + ch - 44.f, 160.f, 44.f);
				drawSecondaryPill(g, replayBtn, L"Повторить демо", fText);
				hits.push_back({ replayBtn, [this] { goToStep(0); } });

				const RectF finishBtn(cx + cw - 190.f, cy + ch - 44.f, 190.f, 44.f);
				drawPrimaryButton(g, finishBtn, L"Закрыть демо", fDisp);
				hits.push_back({ finishBtn, [this] { PostMessageW(hwnd, WM_CLOSE, 0, 0); } });
			} else {
				const RectF finishBtn(cx + cw - 220.f, cy + ch - 44.f, 220.f, 44.f);
				drawPrimaryButton(g, finishBtn, launchAfter ? L"Открыть MawGram" : L"Готово", fDisp);
				hits.push_back({ finishBtn, [this] { launchInstalledOrClose(); } });
			}
		}

		BitBlt(targetDC, 0, 0, pxW, pxH, memDC, 0, 0, SRCCOPY);
	}

	void onClickAt(float x, float y) {
		const PointF pt(x / dpiScale, y / dpiScale);
		for (int i = int(hits.size()) - 1; i >= 0; --i) {
			if (hits[i].rect.Contains(pt)) {
				auto cb = hits[i].onClick;
				if (cb) cb();
				return;
			}
		}
	}

	LRESULT handleMsg(UINT msg, WPARAM wp, LPARAM lp) {
		switch (msg) {
		case WM_TIMER:
			if (wp == kAnimTimerId) tick();
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_PAINT: {
			PAINTSTRUCT ps{};
			HDC dc = BeginPaint(hwnd, &ps);
			paint(dc);
			EndPaint(hwnd, &ps);
			return 0;
		}
		case WM_MOUSEMOVE: {
			mousePos = PointF(float(GET_X_LPARAM(lp)) / dpiScale, float(GET_Y_LPARAM(lp)) / dpiScale);
			bool over = false;
			for (const auto &h : hits) {
				if (h.rect.Contains(mousePos)) { over = true; break; }
			}
			SetCursor(LoadCursorW(nullptr, over ? IDC_HAND : IDC_ARROW));
			return 0;
		}
		case WM_LBUTTONDOWN: {
			const float lx = float(GET_X_LPARAM(lp)) / dpiScale;
			const float ly = float(GET_Y_LPARAM(lp)) / dpiScale;
			bool overHit = false;
			for (const auto &h : hits) {
				if (h.rect.Contains(PointF(lx, ly))) { overHit = true; break; }
			}
			// Allow dragging from anywhere that isn't a control
			if (!overHit) {
				ReleaseCapture();
				SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
				return 0;
			}
			return 0;
		}
		case WM_LBUTTONUP:
			onClickAt(float(GET_X_LPARAM(lp)), float(GET_Y_LPARAM(lp)));
			return 0;
		case WM_DPICHANGED: {
			dpiScale = float(HIWORD(wp)) / 96.f;
			const auto *nr = reinterpret_cast<const RECT*>(lp);
			SetWindowPos(hwnd, nullptr, nr->left, nr->top,
				int(std::round(kLogicalW * dpiScale)),
				int(std::round(kLogicalH * dpiScale)),
				SWP_NOZORDER | SWP_NOACTIVATE);
			return 0;
		}
		case WM_DESTROY:
			KillTimer(hwnd, kAnimTimerId);
			if (worker.joinable()) worker.join();
			if (memBmp) DeleteObject(memBmp);
			if (memDC) DeleteDC(memDC);
			PostQuitMessage(0);
			return 0;
		}
		return DefWindowProcW(hwnd, msg, wp, lp);
	}
};

InstallerApp *gApp = nullptr;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (gApp) {
		gApp->hwnd = hwnd;
		return gApp->handleMsg(msg, wp, lp);
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

void ParseArgs(InstallerApp &app) {
	int argc = 0;
	LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv) return;
	for (int i = 1; i < argc; ++i) {
		std::wstring a = argv[i];
		std::wstring low = a;
		std::transform(low.begin(), low.end(), low.begin(), ::towlower);
		if (low == L"--demo" || low == L"/demo") app.demoMode = true;
		else if (low == L"--uninstall" || low == L"/uninstall") app.uninstallMode = true;
		else if (low == L"/silent" || low == L"/verysilent") app.silentMode = true;
		else if (low == L"/closeapplications") app.closeApps = true;
		else if (low == L"/restartapplications") app.restartApps = true;
		else if (low.starts_with(L"/dir=")) {
			std::wstring d = a.substr(5);
			if (d.size() >= 2 && d.front() == L'"' && d.back() == L'"') d = d.substr(1, d.size() - 2);
			if (!d.empty()) app.installDir = d;
		}
	}
	LocalFree(argv);
}

int RunUninstall(bool silent) {
	wchar_t selfPath[MAX_PATH]{};
	GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
	const fs::path selfFile(selfPath);
	const fs::path dir = selfFile.parent_path();

	if (!silent) {
		const int res = MessageBoxW(
			nullptr,
			L"Удалить MawGram с этого компьютера?\nПапка с данными (tdata) будет сохранена.",
			L"Удаление MawGram",
			MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
		if (res != IDYES) {
			return 0;
		}
	}

	KillRunningMawGram(dir.wstring());
	Sleep(250);

	std::error_code ec;
	wchar_t desk[MAX_PATH]{};
	if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk))) {
		fs::remove(fs::path(desk) / L"MawGram.lnk", ec);
	}
	wchar_t startMenu[MAX_PATH]{};
	if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, startMenu))) {
		fs::remove_all(fs::path(startMenu) / L"MawGram", ec);
	}
	RegDeleteKeyW(
		HKEY_CURRENT_USER,
		L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{7D324782-E0D8-4A3C-BCF8-ECABD916542F}_is1");

	fs::remove(dir / L"MawGram.exe", ec);
	fs::remove_all(dir / L"python", ec);
	for (const auto &entry : fs::directory_iterator(dir, ec)) {
		const auto ext = entry.path().extension().wstring();
		if (_wcsicmp(ext.c_str(), L".dll") == 0) {
			fs::remove(entry.path(), ec);
		}
	}

	std::wstring cmd = L"/c ping 127.0.0.1 -n 2 >nul & del /f /q \"" + selfFile.wstring() + L"\"";
	ShellExecuteW(nullptr, L"open", L"cmd.exe", cmd.c_str(), nullptr, SW_HIDE);
	return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	GdiplusStartupInput gsi{};
	ULONG_PTR gdipToken = 0;
	GdiplusStartup(&gdipToken, &gsi, nullptr);

	int exitCode = 0;
	{
		InstallerApp app;
		app.hInst = hInst;
		ParseArgs(app);

		if (app.uninstallMode) {
			exitCode = RunUninstall(app.silentMode);
		} else if (app.silentMode && !app.demoMode) {
			app.startInstall();
			if (app.worker.joinable()) app.worker.join();
			if (app.restartApps && !app.installFailed) {
				const auto exePath = (fs::path(app.installDir) / L"MawGram.exe").wstring();
				ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, app.installDir.c_str(), SW_SHOWNORMAL);
			}
			exitCode = app.installFailed ? 1 : 0;
		} else {
			app.init();
			app.logoBmp = LoadPngResource(hInst, IDR_LOGO_PNG);
			gApp = &app;

			WNDCLASSEXW wc{};
			wc.cbSize = sizeof(wc);
			wc.style = CS_HREDRAW | CS_VREDRAW;
			wc.lpfnWndProc = WndProc;
			wc.hInstance = hInst;
			wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
			wc.hIconSm = wc.hIcon;
			wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			wc.lpszClassName = L"MawGramGlassInstallerWnd";
			RegisterClassExW(&wc);

			HDC screenDC = GetDC(nullptr);
			app.dpiScale = float(GetDeviceCaps(screenDC, LOGPIXELSX)) / 96.f;
			ReleaseDC(nullptr, screenDC);

			const int w = int(std::round(kLogicalW * app.dpiScale));
			const int h = int(std::round(kLogicalH * app.dpiScale));
			const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
			const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

			HWND hwnd = CreateWindowExW(
				WS_EX_APPWINDOW,
				wc.lpszClassName,
				L"MawGram Setup",
				WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
				x, y, w, h,
				nullptr, nullptr, hInst, nullptr);

			constexpr DWORD kCornerPref = 33;
			constexpr DWORD kCornerRound = 2;
			DwmSetWindowAttribute(hwnd, kCornerPref, &kCornerRound, sizeof(kCornerRound));
			BOOL darkVal = TRUE;
			DwmSetWindowAttribute(hwnd, 20, &darkVal, sizeof(darkVal));

			ShowWindow(hwnd, nCmdShow);
			UpdateWindow(hwnd);
			SetTimer(hwnd, kAnimTimerId, 16, nullptr);

			MSG msg{};
			while (GetMessageW(&msg, nullptr, 0, 0)) {
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			gApp = nullptr;
		}
	}

	GdiplusShutdown(gdipToken);
	CoUninitialize();
	return exitCode;
}
