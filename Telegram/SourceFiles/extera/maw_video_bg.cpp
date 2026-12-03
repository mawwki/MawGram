#include "extera/maw_video_bg.h"

#include "extera/extera_config.h"
#include "extera/maw_glass.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QFileInfo>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QPointer>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QWidget>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
} // extern "C"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace Maw::VideoBg {
namespace {

constexpr auto kMaxDecodeDim = 1280;
constexpr auto kFitCover = 0;
constexpr auto kFitContain = 1;
constexpr auto kFitStretch = 2;
constexpr auto kSyncCheckInterval = crl::time(1000);
// A paint target that has not repainted for this many decoded frames is
// considered hidden / covered and is no longer invalidated per frame.
constexpr auto kTargetStaleFrames = uint64_t(90);
// Processed (blur / saturation) slots are produced on the decoder thread
// only while someone keeps requesting them.
constexpr auto kSlotKeepAlive = crl::time(2000);

void ApplySaturationAndFlip(QImage &img, int satPercent, bool flipH) {
	if (flipH) {
		img = img.mirrored(true, false);
	}
	if (satPercent == 100 || img.isNull()) {
		return;
	}
	const auto s = std::clamp(satPercent, 0, 150) / 100.0f;
	const auto invS = 1.0f - s;
	const auto w = img.width();
	const auto h = img.height();
	for (auto y = 0; y < h; ++y) {
		auto *line = reinterpret_cast<QRgb*>(img.scanLine(y));
		for (auto x = 0; x < w; ++x) {
			const auto px = line[x];
			const auto r = qRed(px);
			const auto g = qGreen(px);
			const auto b = qBlue(px);
			const auto lum = 0.299f * r + 0.587f * g + 0.114f * b;
			const auto nr = std::clamp(int(lum * invS + r * s), 0, 255);
			const auto ng = std::clamp(int(lum * invS + g * s), 0, 255);
			const auto nb = std::clamp(int(lum * invS + b * s), 0, 255);
			line[x] = qRgba(nr, ng, nb, qAlpha(px));
		}
	}
}

// Pure function, safe to call from the decoder thread.
[[nodiscard]] QImage ProcessFrame(
		const QImage &raw,
		int blurPx,
		int satPercent,
		bool flipH) {
	if (raw.isNull()) {
		return QImage();
	}
	if (blurPx > 0) {
		const auto scaleDiv = std::clamp(2 + blurPx / 6, 2, 6);
		const auto smallSize = QSize(
			std::max(32, raw.width() / scaleDiv),
			std::max(32, raw.height() / scaleDiv));
		auto small = raw.scaled(
			smallSize,
			Qt::IgnoreAspectRatio,
			Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		ApplySaturationAndFlip(small, satPercent, flipH);
		const auto passes = std::clamp(1 + blurPx / 8, 1, 3);
		for (auto i = 0; i < passes; ++i) {
			small = Images::Blur(std::move(small), true);
		}
		return small;
	}
	auto copy = raw.copy();
	ApplySaturationAndFlip(copy, satPercent, flipH);
	return copy;
}

class Manager final {
public:
	static Manager &Instance() {
		static Manager instance;
		return instance;
	}

	~Manager() {
		stopThread();
	}

	void ensureSynced(bool force = false) {
		const auto enabled = Enabled();
		const auto path = VideoPath();
		// Called from every paint: avoid a filesystem stat per paint.
		const auto now = crl::now();
		if (!force
			&& _lastSyncCheck > 0
			&& enabled == _syncedEnabled
			&& path == _syncedPath
			&& (now - _lastSyncCheck) < kSyncCheckInterval) {
			return;
		}
		_lastSyncCheck = now;
		_syncedEnabled = enabled;
		_syncedPath = path;
		if (!enabled || path.isEmpty() || !QFileInfo::exists(path)) {
			if (_running.load() || !_loadedPath.isEmpty()) {
				stopThread();
				_loadedPath.clear();
				QMutexLocker lock(&_mutex);
				_currentFrame = QImage();
				_processedSlots[0] = ProcessedSlot();
				_processedSlots[1] = ProcessedSlot();
			}
			return;
		}
		updatePlaybackParamsOnMain();
		if (_loadedPath != path || (!_running.load() && !_failed.load())) {
			startThread(path);
		}
	}

	void invalidateVisuals() {
		{
			QMutexLocker lock(&_mutex);
			_processedSlots[0].image = QImage();
			_processedSlots[1].image = QImage();
		}
		updatePlaybackParamsOnMain();
		repaintWindows();
	}

	void reload() {
		_failed.store(false);
		stopThread();
		_loadedPath.clear();
		{
			QMutexLocker lock(&_mutex);
			_currentFrame = QImage();
			_processedSlots[0] = ProcessedSlot();
			_processedSlots[1] = ProcessedSlot();
		}
		ensureSynced(true);
		repaintWindows();
	}

	[[nodiscard]] bool active() {
		ensureSynced();
		if (!Enabled() || _failed.load()) {
			return false;
		}
		QMutexLocker lock(&_mutex);
		return _running.load() || !_currentFrame.isNull();
	}

	bool paint(
			QPainter &p,
			const QWidget *widget,
			const QRect &rect,
			bool forceBlur,
			bool localOnly = false) {
		ensureSynced();
		if (!widget || rect.isEmpty()) {
			return false;
		}

		const auto blurPx = forceBlur
			? std::max(BlurStrength(), 14)
			: BlurStrength();
		const auto sat = SaturationPercent();
		const auto flipH = FlipHorizontal();

		QImage frame;
		uint64_t frameSeq = 0;
		if (blurPx > 0 || sat != 100 || flipH) {
			frame = ensureProcessed(blurPx, sat, flipH, forceBlur ? 1 : 0);
			QMutexLocker lock(&_mutex);
			frameSeq = _frameSeq;
		} else {
			QMutexLocker lock(&_mutex);
			frame = _currentFrame;
			frameSeq = _frameSeq;
		}

		if (frame.isNull()) {
			return false;
		}
		registerTarget(widget, frameSeq);

		const auto topLevel = localOnly ? nullptr : widget->window();
		const auto winSize = topLevel ? topLevel->size() : widget->size();
		if (winSize.isEmpty()) {
			return false;
		}
		const auto origin = topLevel
			? widget->mapTo(topLevel, rect.topLeft())
			: rect.topLeft();

		const auto imgW = qreal(frame.width());
		const auto imgH = qreal(frame.height());
		const auto winW = qreal(winSize.width());
		const auto winH = qreal(winSize.height());
		if (imgW <= 0. || imgH <= 0.) {
			return false;
		}

		const auto fit = FitMode();
		const auto zoom = ZoomPercent() / 100.0;

		p.save();
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		p.setClipRect(rect);

		if (fit == kFitStretch) {
			const auto scaleX = (winW / imgW) * zoom;
			const auto scaleY = (winH / imgH) * zoom;
			const auto drawW = imgW * scaleX;
			const auto drawH = imgH * scaleY;
			const auto offsetX = (winW - drawW) * 0.5;
			const auto offsetY = (winH - drawH) * 0.5;
			const auto srcRect = QRectF(
				(origin.x() - offsetX) / scaleX,
				(origin.y() - offsetY) / scaleY,
				rect.width() / scaleX,
				rect.height() / scaleY);
			p.drawImage(QRectF(rect), frame, srcRect);
		} else {
			const auto baseScale = (fit == kFitContain)
				? std::min(winW / imgW, winH / imgH)
				: std::max(winW / imgW, winH / imgH);
			const auto scale = baseScale * zoom;
			const auto drawW = imgW * scale;
			const auto drawH = imgH * scale;
			const auto offsetX = (winW - drawW) * 0.5;
			const auto offsetY = (winH - drawH) * 0.5;

			if (fit == kFitContain) {
				p.fillRect(rect, Qt::black);
			}
			const auto targetRect = QRectF(
				rect.left() - origin.x() + offsetX,
				rect.top() - origin.y() + offsetY,
				drawW,
				drawH);
			p.drawImage(targetRect, frame);
		}

		const auto tint = TintPercent();
		if (tint > 0) {
			auto tc = Maw::Glass::AccentColor();
			tc.setAlphaF(std::clamp(tint / 100.0, 0.0, 0.65));
			p.fillRect(rect, tc);
		}

		const auto dim = DimPercent();
		if (dim > 0) {
			p.fillRect(rect, QColor(0, 0, 0, int(std::round(dim * 2.55))));
		}
		p.restore();
		return true;
	}

private:
	void stopThread() {
		_generation.fetch_add(1);
		_stopFlag.store(true);
		if (_thread.joinable()) {
			_thread.join();
		}
		_running.store(false);
	}

	void startThread(const QString &path) {
		stopThread();
		_loadedPath = path;
		_failed.store(false);
		_stopFlag.store(false);
		_running.store(true);
		const auto gen = _generation.load();
		const auto utf8Path = path.toUtf8();

		_thread = std::thread([this, utf8Path, gen] {
			decodeLoop(utf8Path, gen);
		});
	}

	void decodeLoop(const QByteArray &utf8Path, uint64_t gen) {
		AVFormatContext *fmt = nullptr;
		if (avformat_open_input(&fmt, utf8Path.constData(), nullptr, nullptr) < 0 || !fmt) {
			_failed.store(true);
			_running.store(false);
			return;
		}

		struct Cleanup {
			AVFormatContext *fmt = nullptr;
			AVCodecContext *codec = nullptr;
			SwsContext *sws = nullptr;
			AVFrame *frame = nullptr;
			AVPacket *pkt = nullptr;
			~Cleanup() {
				if (pkt) av_packet_free(&pkt);
				if (frame) av_frame_free(&frame);
				if (sws) sws_freeContext(sws);
				if (codec) avcodec_free_context(&codec);
				if (fmt) avformat_close_input(&fmt);
			}
		} res;
		res.fmt = fmt;

		if (avformat_find_stream_info(fmt, nullptr) < 0) {
			_failed.store(true);
			_running.store(false);
			return;
		}

		const AVCodec *decoder = nullptr;
		const auto streamIdx = av_find_best_stream(
			fmt,
			AVMEDIA_TYPE_VIDEO,
			-1,
			-1,
			&decoder,
			0);
		if (streamIdx < 0 || !decoder) {
			_failed.store(true);
			_running.store(false);
			return;
		}

		res.codec = avcodec_alloc_context3(decoder);
		if (!res.codec) {
			_failed.store(true);
			_running.store(false);
			return;
		}
		if (avcodec_parameters_to_context(
				res.codec,
				fmt->streams[streamIdx]->codecpar) < 0) {
			_failed.store(true);
			_running.store(false);
			return;
		}
		res.codec->thread_count = 2;
		if (avcodec_open2(res.codec, decoder, nullptr) < 0) {
			_failed.store(true);
			_running.store(false);
			return;
		}

		res.frame = av_frame_alloc();
		res.pkt = av_packet_alloc();
		if (!res.frame || !res.pkt) {
			_failed.store(true);
			_running.store(false);
			return;
		}

		const auto srcW = std::max(1, res.codec->width);
		const auto srcH = std::max(1, res.codec->height);
		auto outW = srcW;
		auto outH = srcH;
		if (outW > kMaxDecodeDim || outH > kMaxDecodeDim) {
			const auto factor = double(kMaxDecodeDim) / std::max(outW, outH);
			outW = std::max(2, int(std::round(outW * factor)) & ~1);
			outH = std::max(2, int(std::round(outH * factor)) & ~1);
		}

		const auto stream = fmt->streams[streamIdx];
		auto sourceFps = 30.0;
		if (stream->avg_frame_rate.num > 0 && stream->avg_frame_rate.den > 0) {
			sourceFps = av_q2d(stream->avg_frame_rate);
		} else if (stream->r_frame_rate.num > 0 && stream->r_frame_rate.den > 0) {
			sourceFps = av_q2d(stream->r_frame_rate);
		}
		sourceFps = std::clamp(sourceFps, 10.0, 60.0);

		auto lastTick = std::chrono::steady_clock::now();
		int eofStreak = 0;

		while (!_stopFlag.load()) {
			if (_pausedAtomic.load()) {
				if (!_pauseCheckPending.exchange(true)) {
					crl::on_main([this, gen] {
						_pauseCheckPending.store(false);
						if (_generation.load() == gen && !_stopFlag.load()) {
							updatePlaybackParamsOnMain();
						}
					});
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				lastTick = std::chrono::steady_clock::now();
				continue;
			}

			const auto readRes = av_read_frame(fmt, res.pkt);
			if (readRes == AVERROR_EOF) {
				if (++eofStreak > 3) {
					_failed.store(true);
					break;
				}
				av_seek_frame(fmt, streamIdx, 0, AVSEEK_FLAG_BACKWARD);
				avcodec_flush_buffers(res.codec);
				continue;
			} else if (readRes < 0) {
				std::this_thread::sleep_for(std::chrono::milliseconds(16));
				continue;
			}

			if (res.pkt->stream_index != streamIdx) {
				av_packet_unref(res.pkt);
				continue;
			}

			const auto sendRes = avcodec_send_packet(res.codec, res.pkt);
			av_packet_unref(res.pkt);
			if (sendRes < 0 && sendRes != AVERROR(EAGAIN)) {
				continue;
			}

			while (!_stopFlag.load()) {
				const auto recvRes = avcodec_receive_frame(res.codec, res.frame);
				if (recvRes == AVERROR(EAGAIN) || recvRes == AVERROR_EOF) {
					break;
				} else if (recvRes < 0) {
					break;
				}
				eofStreak = 0;

				const auto fw = res.frame->width;
				const auto fh = res.frame->height;
				const auto ffmt = AVPixelFormat(res.frame->format);
				if (fw <= 0 || fh <= 0 || ffmt == AV_PIX_FMT_NONE) {
					continue;
				}

				res.sws = sws_getCachedContext(
					res.sws,
					fw,
					fh,
					ffmt,
					outW,
					outH,
					AV_PIX_FMT_BGRA,
					SWS_BILINEAR,
					nullptr,
					nullptr,
					nullptr);
				if (!res.sws) {
					continue;
				}

				QImage img(outW, outH, QImage::Format_ARGB32_Premultiplied);
				uint8_t *dstData[4] = { img.bits(), nullptr, nullptr, nullptr };
				int dstLinesize[4] = { int(img.bytesPerLine()), 0, 0, 0 };
				sws_scale(
					res.sws,
					res.frame->data,
					res.frame->linesize,
					0,
					fh,
					dstData,
					dstLinesize);

				// Blur / saturation / flip on this thread, not in paintEvent.
				ProcessedSlot ready[2];
				const auto slotNow = crl::now();
				for (auto i = 0; i != 2; ++i) {
					const auto stamp = _slotWantedAt[i].load();
					if (!stamp || (slotNow - stamp) > kSlotKeepAlive) {
						continue;
					}
					const auto wantBlur = _slotBlur[i].load();
					const auto wantSat = _slotSat[i].load();
					const auto wantFlip = _slotFlip[i].load();
					if (wantBlur <= 0 && wantSat == 100 && !wantFlip) {
						continue;
					}
					ready[i].image = ProcessFrame(img, wantBlur, wantSat, wantFlip);
					ready[i].blurPx = wantBlur;
					ready[i].sat = wantSat;
					ready[i].flipH = wantFlip;
				}

				{
					QMutexLocker lock(&_mutex);
					_currentFrame = std::move(img);
					++_frameSeq;
					for (auto i = 0; i != 2; ++i) {
						if (!ready[i].image.isNull()) {
							ready[i].frameSeq = _frameSeq;
							_processedSlots[i] = std::move(ready[i]);
						}
					}
				}

				if (!_repaintPending.exchange(true)) {
					crl::on_main([this, gen] {
						_repaintPending.store(false);
						if (_generation.load() == gen && !_stopFlag.load()) {
							updatePlaybackParamsOnMain();
							repaintTargets();
						}
					});
				}

				const auto speedMul = _speedPercent.load() / 100.0;
				const auto capFps = double(_targetFps.load());
				const auto effFps = std::clamp(sourceFps * speedMul, 5.0, capFps);
				const auto frameInterval = std::chrono::microseconds(
					int64_t(1000000.0 / effFps));

				const auto now = std::chrono::steady_clock::now();
				const auto nextDue = lastTick + frameInterval;
				if (nextDue > now) {
					std::this_thread::sleep_until(nextDue);
					lastTick = nextDue;
				} else {
					lastTick = now;
				}
			}
		}
		_running.store(false);
	}

	void updatePlaybackParamsOnMain() {
		auto hasVisibleWindow = false;
		for (const auto top : QApplication::topLevelWidgets()) {
			if (top && top->isVisible() && !top->isMinimized()) {
				hasVisibleWindow = true;
				break;
			}
		}
		const auto paused = !hasVisibleWindow
			|| (PauseWhenInactive()
				&& QApplication::applicationState() != Qt::ApplicationActive);
		_pausedAtomic.store(paused);
		_speedPercent.store(SpeedPercent());
		_targetFps.store(TargetFps());
	}

	struct ProcessedSlot {
		QImage image;
		uint64_t frameSeq = 0;
		int blurPx = -1;
		int sat = 100;
		bool flipH = false;
	};

	[[nodiscard]] QImage ensureProcessed(
			int blurPx,
			int satPercent,
			bool flipH,
			int slotIndex) {
		// Ask the decoder thread to prepare this variant for next frames.
		_slotBlur[slotIndex].store(blurPx);
		_slotSat[slotIndex].store(satPercent);
		_slotFlip[slotIndex].store(flipH);
		_slotWantedAt[slotIndex].store(crl::now());

		QImage raw;
		uint64_t seq = 0;
		{
			QMutexLocker lock(&_mutex);
			if (_currentFrame.isNull()) {
				return QImage();
			}
			const auto &slot = _processedSlots[slotIndex];
			if (!slot.image.isNull()
				&& slot.frameSeq == _frameSeq
				&& slot.blurPx == blurPx
				&& slot.sat == satPercent
				&& slot.flipH == flipH) {
				return slot.image;
			}
			raw = _currentFrame;
			seq = _frameSeq;
		}

		// Fallback (first frame / settings just changed): process once here.
		auto processed = ProcessFrame(raw, blurPx, satPercent, flipH);

		{
			QMutexLocker lock(&_mutex);
			auto &slot = _processedSlots[slotIndex];
			slot.image = processed;
			slot.frameSeq = seq;
			slot.blurPx = blurPx;
			slot.sat = satPercent;
			slot.flipH = flipH;
		}
		return processed;
	}

	struct PaintTarget {
		QPointer<QWidget> widget;
		uint64_t lastSeenSeq = 0;
	};

	void registerTarget(const QWidget *widget, uint64_t seq) {
		auto *mutableWidget = const_cast<QWidget*>(widget);
		for (auto &entry : _targets) {
			if (entry.widget == mutableWidget) {
				entry.lastSeenSeq = seq;
				return;
			}
		}
		_targets.push_back({ QPointer<QWidget>(mutableWidget), seq });
	}

	void repaintTargets() {
		uint64_t curSeq = 0;
		{
			QMutexLocker lock(&_mutex);
			curSeq = _frameSeq;
		}
		auto writeIdx = size_t(0);
		for (auto i = size_t(0); i < _targets.size(); ++i) {
			auto &entry = _targets[i];
			const auto w = entry.widget.data();
			if (!w) {
				continue;
			}
			if (curSeq > entry.lastSeenSeq
				&& (curSeq - entry.lastSeenSeq) > kTargetStaleFrames) {
				continue;
			}
			_targets[writeIdx++] = entry;
			if (w->isVisible() && !w->size().isEmpty()) {
				const auto top = w->window();
				if (top && top->isVisible() && !top->isMinimized()) {
					w->update();
				}
			}
		}
		_targets.resize(writeIdx);
	}

	void repaintWindows() {
		for (const auto top : QApplication::topLevelWidgets()) {
			if (!top || !top->isVisible() || top->isMinimized()) {
				continue;
			}
			top->update();
			for (const auto child : top->findChildren<QWidget*>()) {
				if (child && child->isVisible() && !child->size().isEmpty()) {
					child->update();
				}
			}
		}
	}

	QString _loadedPath;
	crl::time _lastSyncCheck = 0;
	bool _syncedEnabled = false;
	QString _syncedPath;
	std::thread _thread;
	std::atomic<bool> _stopFlag = false;
	std::atomic<bool> _running = false;
	std::atomic<bool> _failed = false;
	std::atomic<bool> _repaintPending = false;
	std::atomic<bool> _pauseCheckPending = false;
	std::atomic<bool> _pausedAtomic = false;
	std::atomic<int> _speedPercent = 100;
	std::atomic<int> _targetFps = 30;
	std::atomic<uint64_t> _generation = 0;

	std::atomic<int> _slotBlur[2] = { 0, 0 };
	std::atomic<int> _slotSat[2] = { 100, 100 };
	std::atomic<bool> _slotFlip[2] = { false, false };
	std::atomic<crl::time> _slotWantedAt[2] = { 0, 0 };

	std::vector<PaintTarget> _targets;

	QMutex _mutex;
	QImage _currentFrame;
	uint64_t _frameSeq = 0;
	ProcessedSlot _processedSlots[2];
};

} // namespace

bool Enabled() {
	return Extera::Bool(u"maw_video_bg_enabled"_q);
}

bool Active() {
	return Manager::Instance().active();
}

QString VideoPath() {
	return Extera::String(u"maw_video_bg_path"_q);
}

int DimPercent() {
	return std::clamp(Extera::Int(u"maw_video_bg_dim"_q), 0, 85);
}

int BlurStrength() {
	return std::clamp(Extera::Int(u"maw_video_bg_blur"_q), 0, 24);
}

int SpeedPercent() {
	return std::clamp(Extera::Int(u"maw_video_bg_speed"_q), 25, 200);
}

int TargetFps() {
	return std::clamp(Extera::Int(u"maw_video_bg_fps"_q), 15, 60);
}

int FitMode() {
	return std::clamp(Extera::Int(u"maw_video_bg_fit"_q), 0, 2);
}

int ZoomPercent() {
	return std::clamp(Extera::Int(u"maw_video_bg_zoom"_q), 100, 160);
}

int TintPercent() {
	return std::clamp(Extera::Int(u"maw_video_bg_tint"_q), 0, 60);
}

int SaturationPercent() {
	return std::clamp(Extera::Int(u"maw_video_bg_saturation"_q), 0, 150);
}

bool FlipHorizontal() {
	return Extera::Bool(u"maw_video_bg_flip"_q);
}

bool PauseWhenInactive() {
	return Extera::Bool(u"maw_video_bg_pause_inactive"_q);
}

void Reload() {
	Manager::Instance().reload();
}

bool Paint(
		QPainter &p,
		const QWidget *widget,
		const QRect &rect,
		bool forceBlur) {
	return Manager::Instance().paint(p, widget, rect, forceBlur, false);
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Живые обои / видео-фон чатов"_q));
		box->setWidth(st::boxWideWidth);

		const auto content = box->verticalLayout();

		// Live preview widget.
		const auto preview = content->add(
			object_ptr<Ui::RpWidget>(content),
			st::boxRowPadding);
		preview->resize(preview->width(), 126);
		preview->paintRequest() | rpl::on_next([=](QRect) {
			QPainter p(preview);
			auto hq = PainterHighQualityEnabler(p);
			const auto r = preview->rect();
			QPainterPath clip;
			clip.addRoundedRect(QRectF(r), 14., 14.);
			p.setClipPath(clip);

			if (!Active()
				|| !Manager::Instance().paint(p, preview, r, false, true)) {
				p.fillRect(r, st::windowBgOver);
				p.setPen(st::windowSubTextFg);
				p.setFont(st::normalFont);
				p.drawText(
					r,
					Qt::AlignCenter,
					u"Выберите видео для предпросмотра живых обоев"_q);
			} else {
				// Draw sample message bubble over live video.
				const auto bubble = QRectF(r.width() - 185, r.height() - 48, 170, 34);
				auto bc = Maw::Glass::AccentColor();
				bc.setAlphaF(0.75);
				p.setPen(Qt::NoPen);
				p.setBrush(bc);
				p.drawRoundedRect(bubble, 14., 14.);
				p.setPen(Qt::white);
				p.setFont(st::normalFont);
				p.drawText(bubble, Qt::AlignCenter, u"Предпросмотр чата"_q);
			}
		}, preview->lifetime());

		const auto enableBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Включить живые видео-обои"_q),
			st::settingsButtonNoIcon));
		enableBtn->toggleOn(
			Extera::Config::Instance().boolChanges(u"maw_video_bg_enabled"_q));
		enableBtn->toggledChanges() | rpl::on_next([=](bool value) {
			Extera::Config::Instance().setBool(u"maw_video_bg_enabled"_q, value);
			Reload();
		}, enableBtn->lifetime());

		const auto pauseBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Пауза, когда окно неактивно"_q),
			st::settingsButtonNoIcon));
		pauseBtn->toggleOn(rpl::single(PauseWhenInactive()));
		pauseBtn->toggledChanges() | rpl::on_next([=](bool value) {
			Extera::Config::Instance().setBool(
				u"maw_video_bg_pause_inactive"_q,
				value);
		}, pauseBtn->lifetime());

		const auto flipBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Отразить видео по горизонтали"_q),
			st::settingsButtonNoIcon));
		flipBtn->toggleOn(rpl::single(FlipHorizontal()));
		flipBtn->toggledChanges() | rpl::on_next([=](bool value) {
			Extera::Config::Instance().setBool(u"maw_video_bg_flip"_q, value);
			Manager::Instance().invalidateVisuals();
		}, flipBtn->lifetime());

		Ui::AddSubsectionTitle(
			content,
			Extera::Config::Instance().stringChanges(u"maw_video_bg_path"_q)
			| rpl::map([](const QString &path) {
				if (path.isEmpty()) {
					return u"Файл: не выбран"_q;
				}
				return u"Файл: "_q + QFileInfo(path).fileName();
			}));

		const auto chooseBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Выбрать видео (.mp4, .webm, .mov, .mkv, .gif)"_q),
			st::settingsButtonNoIcon));
		chooseBtn->setClickedCallback([=] {
			const auto file = QFileDialog::getOpenFileName(
				box,
				u"Выберите видео для фона чатов"_q,
				QString(),
				u"Видео и GIF (*.mp4 *.webm *.mov *.mkv *.gif *.avi);;Все файлы (*.*)"_q);
			if (!file.isEmpty()) {
				Extera::Config::Instance().setString(u"maw_video_bg_path"_q, file);
				Extera::Config::Instance().setBool(u"maw_video_bg_enabled"_q, true);
				Reload();
			}
		});

		const auto clearBtn = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(u"Убрать видео-фон"_q),
			st::settingsButtonNoIcon));
		clearBtn->setClickedCallback([=] {
			Extera::Config::Instance().setString(u"maw_video_bg_path"_q, QString());
			Extera::Config::Instance().setBool(u"maw_video_bg_enabled"_q, false);
			Reload();
		});

		Ui::AddSubsectionTitle(content, rpl::single(u"Режим заполнения"_q));
		const auto fitStrip = content->add(
			object_ptr<Ui::RpWidget>(content),
			st::boxRowPadding);
		fitStrip->resize(fitStrip->width(), 42);
		fitStrip->setCursor(style::cur_pointer);

		const auto fitLabels = std::array<QString, 3>{
			u"Заполнить"_q,
			u"Вместить"_q,
			u"Растянуть"_q,
		};

		fitStrip->paintRequest() | rpl::on_next([=](QRect) {
			QPainter p(fitStrip);
			auto hq = PainterHighQualityEnabler(p);
			const auto cur = FitMode();
			const auto accent = Maw::Glass::AccentColor();
			const auto gap = 6.;
			const auto cellW = (fitStrip->width() - gap * 2.) / 3.;
			for (auto i = 0; i < 3; ++i) {
				const auto r = QRectF(i * (cellW + gap), 2., cellW, fitStrip->height() - 4.);
				const auto active = (i == cur);
				auto bg = active ? accent : st::windowBgOver->c;
				if (active) {
					bg.setAlphaF(0.22);
				}
				p.setPen(active ? QPen(accent, 1.5) : Qt::NoPen);
				p.setBrush(bg);
				p.drawRoundedRect(r, 11., 11.);

				p.setPen(active ? accent : st::windowFg->c);
				p.setFont(st::semiboldFont);
				p.drawText(r, Qt::AlignCenter, fitLabels[i]);
			}
		}, fitStrip->lifetime());

		fitStrip->events() | rpl::on_next([=](not_null<QEvent*> e) {
			if (e->type() == QEvent::MouseButtonPress) {
				const auto me = static_cast<QMouseEvent*>(e.get());
				const auto gap = 6.;
				const auto cellW = (fitStrip->width() - gap * 2.) / 3.;
				const auto idx = std::clamp(int(me->position().x() / (cellW + gap)), 0, 2);
				Extera::Config::Instance().setInt(u"maw_video_bg_fit"_q, idx);
				fitStrip->update();
				Manager::Instance().invalidateVisuals();
			}
		}, fitStrip->lifetime());

		const auto addSlider = [&](
				const QString &title,
				const QString &key,
				int minVal,
				int maxVal,
				const QString &suffix) {
			Ui::AddSubsectionTitle(
				content,
				Extera::Config::Instance().intChanges(key)
				| rpl::map([=](int v) {
					return title + u": "_q + QString::number(v) + suffix;
				}));
			const auto slider = content->add(
				object_ptr<Ui::MediaSlider>(content, st::defaultContinuousSlider),
				st::settingsScalePadding);
			slider->resize(slider->width(), st::defaultContinuousSlider.seekSize.height());
			const auto current = std::clamp(Extera::Int(key), minVal, maxVal);
			slider->setValue(
				float64(current - minVal) / std::max(1, maxVal - minVal));
			const auto apply = [=](float64 progress) {
				const auto val = minVal + int(std::round(progress * (maxVal - minVal)));
				Extera::Config::Instance().setInt(key, val);
				Manager::Instance().invalidateVisuals();
			};
			slider->setChangeProgressCallback(apply);
			slider->setChangeFinishedCallback(apply);
		};

		addSlider(u"Затемнение"_q, u"maw_video_bg_dim"_q, 0, 85, u"%"_q);
		addSlider(u"Размытие"_q, u"maw_video_bg_blur"_q, 0, 24, u" px"_q);
		addSlider(u"Тонирование акцентом темы"_q, u"maw_video_bg_tint"_q, 0, 60, u"%"_q);
		addSlider(u"Насыщенность (0% = Ч/Б)"_q, u"maw_video_bg_saturation"_q, 0, 150, u"%"_q);
		addSlider(u"Масштаб (Зум)"_q, u"maw_video_bg_zoom"_q, 100, 160, u"%"_q);
		addSlider(u"Скорость воспроизведения"_q, u"maw_video_bg_speed"_q, 25, 200, u"%"_q);
		addSlider(u"Макс. частота кадров (FPS)"_q, u"maw_video_bg_fps"_q, 15, 60, u" fps"_q);

		box->addButton(rpl::single(u"Готово"_q), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Maw::VideoBg
