#include "extera/extera_full_player.h"

#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "ui/effects/animations.h"
#include "ui/image/image.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "window/window_session_controller.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_session.h"
#include "media/media_common.h"
#include "ui/layers/box_content.h"
#include "base/call_delayed.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include "styles/style_layers.h"
#include "extera/extera_plugins.h"
#include "extera/maw_optimization.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_widgets.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

namespace Extera::FullPlayer {
namespace {

using Type = AudioMsgId::Type;

[[nodiscard]] int S(int value) {
	return style::ConvertScale(value);
}

struct Line {
	crl::time time = 0;
	QString text;
	int top = 0;
	int height = 0;
};

enum class Lyrics {
	Loading,
	Synced,
	Plain,
	None,
};

enum class Button {
	None,
	Previous,
	Play,
	Next,
	Slider,
	Line,
	Shuffle,
	Repeat,
	ShowMessage,
	CopyLyrics,
	Queue,
	QueueToggle,
};

[[nodiscard]] std::vector<Line> ParseSynced(const QString &text) {
	static const auto re = QRegularExpression(
		u"^\\[(\\d+):(\\d+(?:\\.\\d+)?)\\]\\s*(.*)$"_q);
	auto result = std::vector<Line>();
	for (const auto &line : text.split('\n')) {
		const auto match = re.match(line.trimmed());
		if (!match.hasMatch()) {
			continue;
		}
		result.push_back({
			.time = match.captured(1).toInt() * crl::time(60000)
				+ crl::time(match.captured(2).toDouble() * 1000),
			.text = match.captured(3).trimmed(),
		});
	}
	return result;
}

[[nodiscard]] QString CleanTitle(QString text) {
	static const auto brackets = QRegularExpression(
		u"\\s*[\\(\\[\\{][^\\)\\]\\}]*[\\)\\]\\}]"_q);
	static const auto feat = QRegularExpression(
		u"\\s+(feat\\.?|ft\\.?|featuring)\\s+.*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	static const auto extra = QRegularExpression(
		u"\\s*-\\s*(official|lyrics?|audio|video|remaster).*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	text.replace(brackets, QString());
	text.replace(feat, QString());
	text.replace(extra, QString());
	text.replace('_', ' ');
	return text.simplified();
}

[[nodiscard]] QString FirstArtist(const QString &artist) {
	static const auto split = QRegularExpression(
		u"\\s*(,|&|\\bx\\b|\\band\\b|;)\\s*"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto parts = artist.split(split, Qt::SkipEmptyParts);
	return parts.isEmpty() ? artist : parts.front().trimmed();
}

struct ScriptCounts {
	int cyrillic = 0;
	int latin = 0;
	int cjk = 0;
	int totalLetters = 0;
};

[[nodiscard]] ScriptCounts CountScripts(const QString &text) {
	auto c = ScriptCounts();
	for (const auto ch : text) {
		const auto u = ch.unicode();
		if ((u >= 0x0400 && u <= 0x052F) || (u >= 0x2DE0 && u <= 0x2DFF)
			|| (u >= 0xA640 && u <= 0xA69F)) {
			++c.cyrillic;
			++c.totalLetters;
		} else if ((u >= 0x4E00 && u <= 0x9FFF)
			|| (u >= 0x3400 && u <= 0x4DBF)
			|| (u >= 0x3040 && u <= 0x30FF)
			|| (u >= 0xAC00 && u <= 0xD7AF)) {
			++c.cjk;
			++c.totalLetters;
		} else if (ch.isLetter() && u < 0x0250) {
			++c.latin;
			++c.totalLetters;
		}
	}
	return c;
}

[[nodiscard]] QString NormalizeForMatch(const QString &text) {
	auto out = QString();
	out.reserve(text.size());
	auto prevSpace = true;
	for (const auto ch : CleanTitle(text).toLower()) {
		if (ch.isLetterOrNumber()) {
			out.append(ch);
			prevSpace = false;
		} else if (!prevSpace) {
			out.append(' ');
			prevSpace = true;
		}
	}
	return out.trimmed();
}

[[nodiscard]] bool LyricsScriptMatches(
		const QString &queryText,
		const QString &lyricsText) {
	const auto l = CountScripts(lyricsText);
	if (l.totalLetters < 12) {
		return true;
	}
	const auto q = CountScripts(queryText);
	const auto cjkRatio = double(l.cjk) / l.totalLetters;
	const auto cyrRatio = double(l.cyrillic) / l.totalLetters;
	// Reject CJK lyrics when the track title/artist has no CJK characters.
	if (q.cjk == 0 && (cjkRatio >= 0.12 || l.cjk >= 8)) {
		return false;
	}
	// Reject non-Cyrillic lyrics when the track metadata is strongly Cyrillic.
	if (q.cyrillic >= 3 && q.cyrillic >= q.latin && cyrRatio < 0.10) {
		return false;
	}
	return true;
}

[[nodiscard]] int TextMatchScore(
		const QString &queryRaw,
		const QString &candidateRaw) {
	const auto q = NormalizeForMatch(queryRaw);
	const auto c = NormalizeForMatch(candidateRaw);
	if (q.isEmpty() || c.isEmpty()) {
		return 0;
	}
	if (q == c) {
		return 120;
	}
	if (c.contains(q) || q.contains(c)) {
		return 80;
	}
	const auto qWords = q.split(' ', Qt::SkipEmptyParts);
	const auto cWords = c.split(' ', Qt::SkipEmptyParts);
	if (qWords.isEmpty() || cWords.isEmpty()) {
		return 0;
	}
	auto hits = 0;
	for (const auto &w : qWords) {
		if (cWords.contains(w)) {
			++hits;
		}
	}
	return (hits > 0) ? (hits * 60 / int(qWords.size())) : -40;
}

[[nodiscard]] QString FormatTime(crl::time ms) {
	const auto seconds = std::max(ms, crl::time(0)) / 1000;
	return u"%1:%2"_q
		.arg(seconds / 60)
		.arg(seconds % 60, 2, 10, QChar('0'));
}

[[nodiscard]] QColor Mix(QColor a, QColor b, float64 progress) {
	return QColor(
		anim::interpolate(a.red(), b.red(), progress),
		anim::interpolate(a.green(), b.green(), progress),
		anim::interpolate(a.blue(), b.blue(), progress));
}

struct ExdColors {
	bool md3 = false;
	QColor bg;
	QColor fg;
	QColor sub;
	QColor accent;
	QColor onAccent;
	QColor card;
	QColor raised;
	QColor tonal;
};

[[nodiscard]] ExdColors ExdPalette() {
	auto result = ExdColors();
	result.md3 = style::Md3Enabled();
	if (!result.md3) {
		return result;
	}
	const auto mix = [](QColor a, QColor b, float64 k) {
		return QColor(
			anim::interpolate(a.red(), b.red(), k),
			anim::interpolate(a.green(), b.green(), k),
			anim::interpolate(a.blue(), b.blue(), k));
	};
	result.bg = st::windowBg->c;
	result.fg = st::windowFg->c;
	result.sub = st::windowSubTextFg->c;
	result.accent = st::windowBgActive->c;
	result.onAccent = st::windowBg->c;
	result.card = mix(result.bg, result.fg, 0.055);
	result.raised = mix(result.bg, result.fg, 0.08);
	result.tonal = mix(result.bg, result.accent, 0.22);
	return result;
}

[[nodiscard]] QColor Darken(QColor color, float64 amount) {
	return QColor(
		int(color.red() * amount),
		int(color.green() * amount),
		int(color.blue() * amount));
}

class View final : public Ui::RpWidget {
public:
	View(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	~View() override;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void wheelEvent(QWheelEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	struct QueueEntry {
		AudioMsgId id;
		int index = 0;
		QString title;
		QString performer;
		QString duration;
	};

	void loadTrack();
	void reloadQueue();
	void paintQueue(QPainter &p);
	void seekRelative(crl::time delta);
	base::unique_qptr<Ui::PopupMenu> _pluginMenu;
	void checkCover();
	void applyCover(QImage image);
	void requestLyrics();
	void tryLyrics(
		int requestId,
		std::vector<std::pair<QUrl, bool>> urls,
		int index,
		int attempt = 0);
	void tryNetEase(int requestId);
	void loadNetEaseLyric(int requestId, qint64 id);
	bool applyLyrics(const QJsonObject &object);
	void layoutLines();
	bool updateCurrentLine();
	void seekTo(float64 progress);
	void paintControls(QPainter &p);
	void paintControlsMd3(QPainter &p);
	void paintLyrics(QPainter &p);
	[[nodiscard]] Button buttonAt(QPoint point, int *line = nullptr) const;
	[[nodiscard]] crl::time position() const;
	[[nodiscard]] crl::time length() const;
	[[nodiscard]] QRect coverRect() const;
	[[nodiscard]] QRect sliderRect() const;
	[[nodiscard]] QPoint buttonCenter(Button button) const;
	[[nodiscard]] QRect lyricsRect() const;
	[[nodiscard]] QRect lyricsCardRect() const;
	[[nodiscard]] QRect queueRect() const;
	[[nodiscard]] int queueVisibleRows() const;
	[[nodiscard]] int queueRowAt(int y) const;

	const not_null<Window::SessionController*> _controller;
	const int _height = 0;
	const style::font _titleFont;
	const style::font _subtitleFont;
	const style::font _timeFont;
	const style::font _lineFont;
	const style::font _currentFont;

	DocumentData *_document = nullptr;
	FullMsgId _context;
	std::shared_ptr<Data::DocumentMedia> _media;
	QString _title;
	QString _performer;
	QImage _cover;
	QImage _coverScaled;
	QSize _coverScaledFor;
	QImage _backdrop;
	QColor _top;
	QColor _bottom;
	QColor _wasTop;
	QColor _wasBottom;
	Ui::Animations::Simple _colors;

	Media::Player::TrackState _state;
	bool _seeking = false;
	float64 _seekValue = 0.;
	float64 _hoverValue = -1.;
	Button _over = Button::None;
	bool _previousAvailable = false;
	bool _nextAvailable = false;
	Ui::Animations::Simple _handleAnim;

	std::vector<QueueEntry> _queue;
	int _queueCurrent = -1;
	int _queueScroll = 0;
	int _queueOver = -1;
	bool _queueExpanded = false;
	bool _queueHidden = false;

	QPointer<QNetworkReply> _activeReply;
	int _requestId = 0;
	Lyrics _lyrics = Lyrics::Loading;
	std::vector<Line> _lines;
	int _linesWidth = 0;
	int _linesHeight = 0;
	int _current = -1;
	float64 _scroll = 0.;
	float64 _scrollFrom = 0.;
	float64 _scrollTo = 0.;
	Ui::Animations::Simple _scrollAnimation;

};

View::View(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: RpWidget(parent)
, _controller(controller)
, _height(S(560))
, _titleFont(S(20), style::FontFlag::Bold, 0)
, _subtitleFont(S(15), style::FontFlags(), 0)
, _timeFont(S(12), style::FontFlags(), 0)
, _lineFont(
	S(17),
	style::Md3Enabled()
		? style::FontFlags()
		: style::FontFlags(style::FontFlag::Bold),
	0)
, _currentFont(S(style::Md3Enabled() ? 21 : 19), style::FontFlag::Bold, 0)
, _top(QColor(40, 40, 48))
, _bottom(QColor(18, 18, 22))
, _wasTop(_top)
, _wasBottom(_bottom) {
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);

	const auto instance = Media::Player::instance();
	instance->updatedNotifier(
	) | rpl::filter([](const Media::Player::TrackState &state) {
		return state.id.type() == Type::Song;
	}) | rpl::on_next([=](const Media::Player::TrackState &state) {
		const auto previous = _state;
		const auto changed = (state.id.audio() != _document);
		_state = state;
		if (changed) {
			loadTrack();
		}
		const auto lineChanged = updateCurrentLine();
		_previousAvailable = instance->previousAvailable(Type::Song);
		_nextAvailable = instance->nextAvailable(Type::Song);
		if (changed
			|| _seeking
			|| lineChanged
			|| (previous.state != state.state)) {
			update();
		} else {
			update(sliderRect().marginsAdded({ S(8), S(18), S(8), S(18) }));
		}
	}, lifetime());

	instance->trackChanged(
	) | rpl::filter(
		rpl::mappers::_1 == Type::Song
	) | rpl::on_next([=] {
		loadTrack();
	}, lifetime());

	instance->playlistChanges(
		Type::Song
	) | rpl::on_next([=] {
		reloadQueue();
		update(queueRect());
	}, lifetime());

	controller->session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		checkCover();
	}, lifetime());

	_state = instance->getState(Type::Song);
	loadTrack();
}

View::~View() {
	++_requestId;
	if (const auto reply = base::take(_activeReply)) {
		reply->abort();
	}
	if (_seeking) {
		Media::Player::instance()->cancelSeeking(Type::Song);
	}
}

int View::resizeGetHeight(int newWidth) {
	_linesWidth = 0;
	_coverScaled = QImage();
	_coverScaledFor = QSize();
	return _height;
}

crl::time View::length() const {
	if (_state.length > 0 && _state.frequency > 0) {
		return _state.length * 1000 / _state.frequency;
	}
	return _document ? crl::time(_document->duration()) * 1000 : 0;
}

crl::time View::position() const {
	if (_seeking) {
		return crl::time(_seekValue * length());
	}
	return (_state.frequency > 0)
		? (_state.position * 1000 / _state.frequency)
		: 0;
}

void View::loadTrack() {
	const auto current = Media::Player::instance()->current(Type::Song);
	const auto document = current.audio();
	if (document == _document && current.contextId() == _context) {
		return;
	}
	if (_seeking) {
		_seeking = false;
		Media::Player::instance()->cancelSeeking(Type::Song);
	}
	_document = document;
	_context = current.contextId();
	_cover = QImage();
	_backdrop = QImage();
	_media = nullptr;
	_title = QString();
	_performer = QString();
	if (const auto song = document ? document->song() : nullptr) {
		_title = song->title;
		_performer = song->performer;
	}
	if (document && _title.isEmpty()) {
		_title = document->filename();
		const auto dot = _title.lastIndexOf('.');
		if (dot > 0) {
			_title = _title.mid(0, dot);
		}
	}
	if (_performer.isEmpty()) {
		const auto split = _title.indexOf(u" - "_q);
		if (split > 0) {
			_performer = _title.mid(0, split).trimmed();
			_title = _title.mid(split + 3).trimmed();
		}
	}
	if (document) {
		_media = document->createMediaView();
		_media->thumbnailWanted(Data::FileOriginMessage(_context));
	}
	applyCover(QImage());
	checkCover();
	requestLyrics();
	reloadQueue();
	_previousAvailable = Media::Player::instance()->previousAvailable(Type::Song);
	_nextAvailable = Media::Player::instance()->nextAvailable(Type::Song);
	update();
}

void View::reloadQueue() {
	const auto instance = Media::Player::instance();
	const auto count = instance->playlistCount(Type::Song);
	_queue.clear();
	_queue.reserve(count);
	for (auto i = 0; i != count; ++i) {
		if (const auto id = instance->playlistTrackAt(Type::Song, i)) {
			const auto document = id.audio();
			const auto song = document ? document->song() : nullptr;
			auto title = song ? song->title : QString();
			if (title.isEmpty() && document) {
				title = document->filename();
			}
			_queue.push_back({
				.id = id,
				.index = i,
				.title = std::move(title),
				.performer = song ? song->performer : QString(),
				.duration = FormatTime(crl::time(document ? document->duration() : 0) * 1000),
			});
		}
	}
	const auto current = instance->playlistCurrentIndex(Type::Song);
	_queueCurrent = -1;
	for (auto i = 0; i != int(_queue.size()); ++i) {
		if (_queue[i].index == current) {
			_queueCurrent = i;
			break;
		}
	}
	const auto visible = queueVisibleRows();
	_queueScroll = std::clamp(
		_queueCurrent - visible / 2,
		0,
		std::max(0, int(_queue.size()) - visible));
	if (_queueOver >= int(_queue.size())) {
		_queueOver = -1;
	}
}

void View::checkCover() {
	if (!_media || !_cover.isNull()) {
		return;
	}
	if (const auto image = _media->thumbnail()) {
		applyCover(image->original());
	}
}

void View::applyCover(QImage image) {
	_wasTop = _top;
	_wasBottom = _bottom;
	_coverScaled = QImage();
	_coverScaledFor = QSize();
	if (image.isNull()) {
		_top = QColor(52, 52, 64);
		_bottom = QColor(18, 18, 24);
	} else {
		_cover = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		const auto tiny = _cover.scaled(
			2,
			2,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		_top = Darken(tiny.pixelColor(0, 0), 0.72);
		_bottom = Darken(tiny.pixelColor(1, 1), 0.38);
		_backdrop = _cover.scaled(
			12,
			12,
			Qt::KeepAspectRatioByExpanding,
			Qt::SmoothTransformation);
	}
	_colors.stop();
	_colors.start([=] { update(); }, 0., 1., 450, anim::easeOutCirc);
}

void View::requestLyrics() {
	const auto requestId = ++_requestId;
	if (const auto reply = base::take(_activeReply)) {
		reply->abort();
	}
	_lyrics = Lyrics::Loading;
	_lines.clear();
	_linesWidth = 0;
	_current = -1;
	_scroll = _scrollFrom = _scrollTo = 0.;
	if (_title.isEmpty()) {
		_lyrics = Lyrics::None;
		return;
	}
	const auto title = CleanTitle(_title);
	const auto artist = CleanTitle(_performer);
	const auto firstArtist = FirstArtist(artist);
	const auto duration = int(length() / 1000);
	auto urls = std::vector<std::pair<QUrl, bool>>();
	const auto add = [&](
			const QString &path,
			std::vector<std::pair<QString, QString>> items,
			bool single) {
		auto query = QUrlQuery();
		for (const auto &[key, value] : items) {
			if (!value.isEmpty()) {
				query.addQueryItem(key, value);
			}
		}
		auto url = QUrl(u"https://lrclib.net/api/"_q + path);
		url.setQuery(query);
		urls.emplace_back(url, single);
	};
	if (!artist.isEmpty()) {
		add(u"get"_q, {
			{ u"track_name"_q, title },
			{ u"artist_name"_q, artist },
			{ u"duration"_q, duration ? QString::number(duration) : QString() },
		}, true);
		add(u"search"_q, {
			{ u"track_name"_q, title },
			{ u"artist_name"_q, firstArtist },
		}, false);
		add(u"search"_q, { { u"q"_q, firstArtist + ' ' + title } }, false);
	}
	add(u"search"_q, { { u"track_name"_q, title } }, false);
	add(u"search"_q, { { u"q"_q, _title } }, false);
	tryLyrics(requestId, std::move(urls), 0);
}

void View::tryLyrics(
		int requestId,
		std::vector<std::pair<QUrl, bool>> urls,
		int index,
		int attempt) {
	if (index >= int(urls.size())) {
		tryNetEase(requestId);
		return;
	}
	auto request = QNetworkRequest(urls[index].first);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"MawGram"_q);
	const auto single = urls[index].second;
	if (const auto previous = base::take(_activeReply)) {
		previous->abort();
	}
	const auto reply = Extera::SharedNetworkManager()->get(request);
	_activeReply = reply;
	const auto weak = QPointer<View>(this);
	connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (!weak
			|| requestId != weak->_requestId
			|| reply->error() == QNetworkReply::OperationCanceledError) {
			return;
		}
		if (weak->_activeReply == reply) {
			weak->_activeReply = nullptr;
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto failed = (status == 503 || status == 429 || status == 0)
			&& reply->error() != QNetworkReply::NoError;
		if (failed && attempt < 4) {
			base::call_delayed(1500 * (attempt + 1), weak.data(), [=] {
				if (weak && requestId == weak->_requestId) {
					weak->tryLyrics(requestId, urls, index, attempt + 1);
				}
			});
			return;
		}
		const auto document = QJsonDocument::fromJson(reply->readAll());
		if (single) {
			if (weak->applyLyrics(document.object())) {
				return;
			}
		} else {
			const auto duration = weak->length() / 1000;
			auto best = QJsonObject();
			auto bestScore = -1;
			const auto queryMeta = weak->_title + ' ' + weak->_performer;
			const auto expectedArtist = FirstArtist(CleanTitle(weak->_performer));
			for (const auto &entry : document.array()) {
				const auto object = entry.toObject();
				const auto syncedText = object.value(
					u"syncedLyrics"_q).toString();
				const auto plainText = object.value(
					u"plainLyrics"_q).toString();
				const auto synced = !syncedText.isEmpty();
				const auto plain = !plainText.isEmpty();
				if (!synced && !plain) {
					continue;
				}
				if (!LyricsScriptMatches(
						queryMeta,
						synced ? syncedText : plainText)) {
					continue;
				}
				const auto titleScore = TextMatchScore(
					weak->_title,
					object.value(u"trackName"_q).toString());
				if (titleScore < 0) {
					continue;
				}
				const auto artistScore = expectedArtist.isEmpty()
					? 0
					: TextMatchScore(
						expectedArtist,
						object.value(u"artistName"_q).toString());
				const auto diff = duration
					? std::abs(object.value(u"duration"_q).toDouble()
						- duration)
					: 0.;
				if (duration && diff > 15.) {
					continue;
				}
				const auto score = (synced ? 100 : 0)
					+ (diff <= 3. ? 50 : diff <= 8. ? 20 : 0)
					+ titleScore
					+ artistScore;
				if (score > bestScore) {
					bestScore = score;
					best = object;
				}
			}
			if (bestScore >= 0 && weak->applyLyrics(best)) {
				return;
			}
		}
		weak->tryLyrics(requestId, urls, index + 1);
	});
}

void View::tryNetEase(int requestId) {
	auto query = QUrlQuery();
	query.addQueryItem(
		u"s"_q,
		(CleanTitle(_performer) + ' ' + CleanTitle(_title)).trimmed());
	query.addQueryItem(u"type"_q, u"1"_q);
	query.addQueryItem(u"limit"_q, u"8"_q);
	auto url = QUrl(u"https://music.163.com/api/search/get"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	if (const auto previous = base::take(_activeReply)) {
		previous->abort();
	}
	const auto reply = Extera::SharedNetworkManager()->get(request);
	_activeReply = reply;
	const auto weak = QPointer<View>(this);
	connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (!weak
			|| requestId != weak->_requestId
			|| reply->error() == QNetworkReply::OperationCanceledError) {
			return;
		}
		if (weak->_activeReply == reply) {
			weak->_activeReply = nullptr;
		}
		const auto songs = QJsonDocument::fromJson(reply->readAll()).object(
		).value(u"result"_q).toObject().value(u"songs"_q).toArray();
		const auto duration = weak->length();
		auto best = qint64(0);
		auto bestScore = -1;
		const auto expectedTitle = CleanTitle(weak->_title);
		const auto expectedArtist = FirstArtist(CleanTitle(weak->_performer));
		const auto expectedQuery = expectedTitle + ' ' + expectedArtist;
		for (const auto &entry : songs) {
			const auto song = entry.toObject();
			const auto songName = song.value(u"name"_q).toString();
			if (!LyricsScriptMatches(expectedQuery, songName)) {
				continue;
			}
			const auto titleScore = TextMatchScore(expectedTitle, songName);
			if (titleScore <= 0) {
				continue;
			}
			auto artistScore = 0;
			if (!expectedArtist.isEmpty()) {
				for (const auto &a : song.value(u"artists"_q).toArray()) {
					artistScore = std::max(
						artistScore,
						TextMatchScore(
							expectedArtist,
							a.toObject().value(u"name"_q).toString()));
				}
			}
			const auto diff = duration
				? std::abs(crl::time(song.value(u"duration"_q).toDouble())
					- duration)
				: crl::time(0);
			if (duration && diff > 15000) {
				continue;
			}
			const auto score = titleScore + artistScore
				+ (diff <= 3000 ? 50 : diff <= 8000 ? 20 : 0);
			if (score > bestScore) {
				bestScore = score;
				best = qint64(song.value(u"id"_q).toDouble());
			}
		}
		if (best) {
			weak->loadNetEaseLyric(requestId, best);
		} else {
			weak->_lyrics = Lyrics::None;
			weak->update();
		}
	});
}

void View::loadNetEaseLyric(int requestId, qint64 id) {
	auto url = QUrl(u"https://music.163.com/api/song/lyric"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"id"_q, QString::number(id));
	query.addQueryItem(u"lv"_q, u"1"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	if (const auto previous = base::take(_activeReply)) {
		previous->abort();
	}
	const auto reply = Extera::SharedNetworkManager()->get(request);
	_activeReply = reply;
	const auto weak = QPointer<View>(this);
	connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (!weak
			|| requestId != weak->_requestId
			|| reply->error() == QNetworkReply::OperationCanceledError) {
			return;
		}
		if (weak->_activeReply == reply) {
			weak->_activeReply = nullptr;
		}
		const auto lyric = QJsonDocument::fromJson(reply->readAll()).object(
		).value(u"lrc"_q).toObject().value(u"lyric"_q).toString();
		auto object = QJsonObject();
		object.insert(u"syncedLyrics"_q, lyric);
		if (lyric.isEmpty() || !weak->applyLyrics(object)) {
			weak->_lyrics = Lyrics::None;
			weak->update();
		}
	});
}

bool View::applyLyrics(const QJsonObject &object) {
	const auto synced = object.value(u"syncedLyrics"_q).toString();
	const auto plain = object.value(u"plainLyrics"_q).toString();
	const auto sample = !synced.isEmpty() ? synced : plain;
	if (!sample.isEmpty()
		&& !LyricsScriptMatches(_title + ' ' + _performer, sample)) {
		return false;
	}
	if (!synced.isEmpty()) {
		_lines = ParseSynced(synced);
		if (!_lines.empty()) {
			_lyrics = Lyrics::Synced;
		}
	}
	if (_lines.empty() && !plain.isEmpty()) {
		for (const auto &text : plain.split('\n')) {
			_lines.push_back({ .time = -1, .text = text.trimmed() });
		}
		_lyrics = Lyrics::Plain;
	}
	if (_lines.empty()) {
		return false;
	}
	_linesWidth = 0;
	_current = -1;
	updateCurrentLine();
	update();
	return true;
}

QRect View::coverRect() const {
	const auto size = S(272);
	return QRect(S(40), S(36), size, size);
}

QRect View::sliderRect() const {
	const auto cover = coverRect();
	if (style::Md3Enabled()) {
		return QRect(cover.x(), S(389), cover.width(), S(10));
	}
	return QRect(cover.x(), S(392), cover.width(), S(4));
}

QPoint View::buttonCenter(Button button) const {
	const auto cover = coverRect();
	const auto x = cover.x() + cover.width() / 2;
	const auto y = S(460);
	const auto row = y + S(56);
	switch (button) {
	case Button::Previous: return QPoint(x - S(76), y);
	case Button::Next: return QPoint(x + S(76), y);
	case Button::Shuffle: return QPoint(x - S(105), row);
	case Button::Repeat: return QPoint(x - S(35), row);
	case Button::ShowMessage: return QPoint(x + S(35), row);
	case Button::CopyLyrics: return QPoint(x + S(105), row);
	default: return QPoint(x, y);
	}
}

QRect View::queueRect() const {
	if ((width() < S(980) && !_queueExpanded)
		|| (width() >= S(980) && _queueHidden)) {
		return QRect();
	}
	const auto w = std::min(S(320), std::max(0, width() - S(64)));
	return QRect(width() - S(32) - w, S(36), w, _height - S(64));
}

int View::queueVisibleRows() const {
	const auto rect = queueRect();
	return rect.isEmpty()
		? 0
		: std::max(0, (rect.height() - S(64)) / S(54));
}

int View::queueRowAt(int y) const {
	const auto rect = queueRect();
	const auto top = rect.y() + S(56);
	if (rect.isEmpty() || y < top || y >= top + queueVisibleRows() * S(54)) {
		return -1;
	}
	const auto index = _queueScroll + (y - top) / S(54);
	return (index >= 0 && index < int(_queue.size())) ? index : -1;
}

QRect View::lyricsCardRect() const {
	const auto left = coverRect().x() + coverRect().width() + S(40);
	const auto queue = queueRect();
	const auto right = (queue.isEmpty() || width() < S(980))
		? width() - S(32)
		: queue.left() - S(24);
	return QRect(
		left,
		S(36),
		std::max(right - left, S(220)),
		_height - S(64));
}

QRect View::lyricsRect() const {
	if (style::Md3Enabled()) {
		return lyricsCardRect().marginsRemoved(
			QMargins(S(24), S(22), S(24), S(22)));
	}
	const auto left = coverRect().right() + S(48);
	const auto queue = queueRect();
	const auto right = (queue.isEmpty() || width() < S(980))
		? width() - S(32)
		: queue.left() - S(24);
	return QRect(
		left,
		S(24),
		std::max(right - left, S(220)),
		_height - S(48));
}

void View::layoutLines() {
	const auto rect = lyricsRect();
	if (_linesWidth == rect.width()) {
		return;
	}
	_linesWidth = rect.width();
	const auto md3 = style::Md3Enabled();
	const auto width = std::max(rect.width(), 1);
	auto top = 0;
	for (auto i = 0; i != int(_lines.size()); ++i) {
		auto &line = _lines[i];
		const auto text = line.text.isEmpty() ? u"..."_q : line.text;
		const auto &font = (!md3 || i == _current) ? _currentFont : _lineFont;
		line.top = top;
		line.height = QFontMetrics(font->f).boundingRect(
			QRect(0, 0, width, 10000),
			Qt::TextWordWrap,
			text).height();
		top += line.height + (md3 ? S(10) : S(14));
	}
	_linesHeight = top;
}

bool View::updateCurrentLine() {
	if (_lyrics != Lyrics::Synced || _lines.empty()) {
		return false;
	}
	layoutLines();
	const auto now = position();
	auto current = -1;
	for (auto i = 0; i != int(_lines.size()); ++i) {
		if (_lines[i].time <= now) {
			current = i;
		} else {
			break;
		}
	}
	if (current == _current) {
		return false;
	}
	const auto old = _current;
	_current = current;
	const auto md3 = style::Md3Enabled();
	const auto width = std::max(lyricsRect().width(), 1);
	const auto relayout = [&](int index) {
		if (index < 0 || index >= int(_lines.size())) {
			return;
		}
		auto &line = _lines[index];
		const auto text = line.text.isEmpty() ? u"..."_q : line.text;
		const auto &font = (!md3 || index == _current)
			? _currentFont
			: _lineFont;
		const auto height = QFontMetrics(font->f).boundingRect(
			QRect(0, 0, width, 10000),
			Qt::TextWordWrap,
			text).height();
		const auto diff = height - line.height;
		if (diff) {
			line.height = height;
			for (auto j = index + 1; j != int(_lines.size()); ++j) {
				_lines[j].top += diff;
			}
			_linesHeight += diff;
		}
	};
	relayout(old);
	relayout(current);
	const auto rect = lyricsRect();
	const auto &line = _lines[std::max(current, 0)];
	const auto target = std::clamp(
		float64(line.top + line.height / 2 - rect.height() / 3),
		0.,
		float64(std::max(_linesHeight - rect.height() / 2, 0)));
	_scrollFrom = _scroll;
	_scrollTo = target;
	_scrollAnimation.stop();
	_scrollAnimation.start([=] {
		_scroll = _scrollFrom
			+ (_scrollTo - _scrollFrom) * _scrollAnimation.value(1.);
		update(lyricsRect());
	}, 0., 1., 420, anim::easeOutCirc);
	return true;
}

Button View::buttonAt(QPoint point, int *line) const {
	const auto toggle = coverRect().topRight() + QPoint(-S(22), S(22));
	if ((point - toggle).manhattanLength() <= S(22)) {
		return Button::QueueToggle;
	}
	if (width() < S(980) && _queueExpanded && !queueRect().isEmpty()
		&& QRect(queueRect().topLeft(), QSize(queueRect().width(), S(50))).contains(point)) {
		return Button::QueueToggle;
	}
	const auto radius = S(26);
	for (const auto button : { Button::Previous, Button::Play, Button::Next }) {
		const auto center = buttonCenter(button);
		if ((point - center).manhattanLength() <= radius * 1.4) {
			return button;
		}
	}
	for (const auto button : {
			Button::Shuffle,
			Button::Repeat,
			Button::ShowMessage,
			Button::CopyLyrics }) {
		const auto center = buttonCenter(button);
		if ((point - center).manhattanLength() <= S(22)) {
			return button;
		}
	}
	if (sliderRect().marginsAdded({ S(6), S(12), S(6), S(12) }).contains(point)) {
		return Button::Slider;
	}
	if (!queueRect().isEmpty() && queueRect().contains(point)) {
		const auto row = queueRowAt(point.y());
		if (row >= 0) {
			if (line) {
				*line = row;
			}
			return Button::Queue;
		}
		return Button::None;
	}
	const auto rect = lyricsRect();
	if (_lyrics == Lyrics::Synced && rect.contains(point)) {
		const auto y = point.y() - rect.y() + int(_scroll);
		for (auto i = 0; i != int(_lines.size()); ++i) {
			const auto &entry = _lines[i];
			if (y >= entry.top && y < entry.top + entry.height) {
				if (line) {
					*line = i;
				}
				return Button::Line;
			}
		}
	}
	return Button::None;
}

void View::seekTo(float64 progress) {
	const auto instance = Media::Player::instance();
	instance->startSeeking(Type::Song);
	instance->finishSeeking(Type::Song, std::clamp(progress, 0., 1.));
}

void View::seekRelative(crl::time delta) {
	const auto total = length();
	if (total <= 0) {
		return;
	}
	const auto target = std::clamp(
		position() + delta,
		crl::time(0),
		std::max(total - 500, crl::time(0)));
	seekTo(float64(target) / total);
}

void View::keyPressEvent(QKeyEvent *e) {
	const auto instance = Media::Player::instance();
	if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) {
		const auto step = (e->modifiers() & Qt::ControlModifier)
			? crl::time(30000)
			: (e->modifiers() & Qt::ShiftModifier)
			? crl::time(15000)
			: crl::time(5000);
		seekRelative(e->key() == Qt::Key_Left ? -step : step);
		return;
	}
	switch (e->key()) {
	case Qt::Key_Space:
		instance->playPause(Type::Song);
		return;
	case Qt::Key_Home:
		seekTo(0.);
		return;
	case Qt::Key_End:
		seekTo(0.999);
		return;
	case Qt::Key_N:
		if (_nextAvailable) {
			instance->next(Type::Song);
		}
		return;
	case Qt::Key_P:
		if (_previousAvailable) {
			instance->previous(Type::Song);
		}
		return;
	default:
		break;
	}
	Ui::RpWidget::keyPressEvent(e);
}

void View::mouseMoveEvent(QMouseEvent *e) {
	const auto sliderArea = sliderRect().marginsAdded({ S(8), S(18), S(8), S(18) });
	if (_seeking) {
		const auto rect = sliderRect();
		if (rect.width() <= 0) {
			return;
		}
		_seekValue = std::clamp(
			float64(e->pos().x() - rect.x()) / rect.width(),
			0.,
			1.);
		update(sliderArea);
		return;
	}
	auto line = -1;
	const auto over = buttonAt(e->pos(), &line);
	if (_over != over || (over == Button::Queue && _queueOver != line)) {
		const auto wasSlider = (_over == Button::Slider);
		_over = over;
		_queueOver = (over == Button::Queue) ? line : -1;
		_hoverValue = (over == Button::Slider && length() > 0)
			? std::clamp(
				float64(e->pos().x() - sliderRect().x()) / sliderRect().width(),
				0.,
				1.)
			: -1.;
		if (wasSlider != (over == Button::Slider)) {
			_handleAnim.start([=] {
				update(sliderArea);
			}, 0., (over == Button::Slider) ? 1. : 0., 160, anim::easeOutCubic);
		}
		setCursor((over == Button::None)
			? style::cur_default
			: style::cur_pointer);
		update();
	} else if (over == Button::Slider && length() > 0) {
		_hoverValue = std::clamp(
			float64(e->pos().x() - sliderRect().x()) / sliderRect().width(),
			0.,
			1.);
		update(sliderArea);
	}
}

void View::leaveEventHook(QEvent *e) {
	if (!_seeking && (_over != Button::None || _queueOver >= 0)) {
		_over = Button::None;
		_queueOver = -1;
		_hoverValue = -1.;
		setCursor(style::cur_default);
		update();
	}
}

void View::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	if (buttonAt(e->pos()) == Button::Slider && length() > 0) {
		_seeking = true;
		_hoverValue = -1.;
		Media::Player::instance()->startSeeking(Type::Song);
		_handleAnim.start([=] {
			update(sliderRect().marginsAdded({ S(8), S(18), S(8), S(18) }));
		}, 0., 1., 140, anim::easeOutCubic);
		mouseMoveEvent(e);
	}
}

void View::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	if (_seeking) {
		mouseMoveEvent(e);
		_seeking = false;
		Media::Player::instance()->finishSeeking(Type::Song, _seekValue);
		_handleAnim.start([=] {
			update(sliderRect().marginsAdded({ S(8), S(18), S(8), S(18) }));
		}, 0., (_over == Button::Slider) ? 1. : 0., 180, anim::easeOutCubic);
		update();
		return;
	}
	auto line = -1;
	const auto instance = Media::Player::instance();
	switch (buttonAt(e->pos(), &line)) {
	case Button::QueueToggle:
		if (width() < S(980)) {
			_queueExpanded = !_queueExpanded;
		} else {
			_queueHidden = !_queueHidden;
		}
		_linesWidth = 0;
		update();
		break;
	case Button::Previous:
		if (_previousAvailable) {
			instance->previous(Type::Song);
		}
		break;
	case Button::Next:
		if (_nextAvailable) {
			instance->next(Type::Song);
		}
		break;
	case Button::Queue:
		if (line >= 0 && line < int(_queue.size())) {
			instance->playPlaylistIndex(Type::Song, _queue[line].index);
		}
		break;
	case Button::Play: instance->playPause(Type::Song); break;
	case Button::Shuffle: {
		auto &settings = Core::App().settings();
		settings.setPlayerOrderMode(
			(settings.playerOrderMode() == Media::OrderMode::Shuffle)
				? Media::OrderMode::Default
				: Media::OrderMode::Shuffle);
		Core::App().saveSettingsDelayed();
		update();
	} break;
	case Button::Repeat: {
		auto &settings = Core::App().settings();
		const auto mode = settings.playerRepeatMode();
		settings.setPlayerRepeatMode((mode == Media::RepeatMode::None)
			? Media::RepeatMode::All
			: (mode == Media::RepeatMode::All)
			? Media::RepeatMode::One
			: Media::RepeatMode::None);
		Core::App().saveSettingsDelayed();
		update();
	} break;
	case Button::ShowMessage:
		if (const auto item = _controller->session().data().message(
				_context)) {
			_controller->showMessage(item);
			for (auto w = parentWidget(); w; w = w->parentWidget()) {
				if (const auto box = dynamic_cast<Ui::BoxContent*>(w)) {
					box->closeBox();
					break;
				}
			}
		}
		break;
	case Button::CopyLyrics:
		if (!_lines.empty()) {
			auto text = QStringList();
			for (const auto &entry : _lines) {
				text.push_back(entry.text);
			}
			QGuiApplication::clipboard()->setText(text.join('\n'));
			_controller->showToast(tr::lng_exd_player_lyrics_copied(tr::now));
		}
		break;
	case Button::Line:
		if (line >= 0 && length() > 0) {
			seekTo(float64(_lines[line].time) / length());
		}
		break;
	default: break;
	}
}

void View::wheelEvent(QWheelEvent *e) {
	const auto queue = queueRect();
	if (!queue.isEmpty() && queue.contains(e->position().toPoint())) {
		if (!e->angleDelta().y()) {
			return;
		}
		const auto visible = queueVisibleRows();
		const auto step = (e->angleDelta().y() > 0) ? -3 : 3;
		_queueScroll = std::clamp(
			_queueScroll + step,
			0,
			std::max(0, int(_queue.size()) - visible));
		update(queue);
		return;
	}
	if (_lyrics != Lyrics::Plain && _lyrics != Lyrics::Synced) {
		return;
	}
	layoutLines();
	const auto rect = lyricsRect();
	_scrollAnimation.stop();
	_scroll = std::clamp(
		_scroll - e->angleDelta().y() / 2.,
		0.,
		float64(std::max(_linesHeight - rect.height() / 2, 0)));
	update();
}

void View::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);

	const auto progress = _colors.value(1.);
	const auto colors = ExdPalette();
	auto gradient = QLinearGradient(0, 0, width() / 3, height());
	gradient.setColorAt(0., Mix(_wasTop, _top, progress));
	gradient.setColorAt(1., Mix(_wasBottom, _bottom, progress));
	const auto radius = st::boxRadius;
	auto clip = QPainterPath();
	clip.addRoundedRect(rect(), radius, radius);
	p.setClipPath(clip);
	if (colors.md3) {
		p.fillRect(rect(), colors.bg);
		auto card = QPainterPath();
		card.addRoundedRect(lyricsCardRect(), S(20), S(20));
		p.fillPath(card, colors.card);
	} else {
		p.fillRect(rect(), gradient);
	}
	if (!colors.md3 && !_backdrop.isNull()) {
		p.setOpacity(0.32 * progress);
		p.drawImage(rect(), _backdrop);
		p.setOpacity(1.);
		auto shade = QLinearGradient(0, 0, 0, height());
		shade.setColorAt(0., QColor(0, 0, 0, 40));
		shade.setColorAt(1., QColor(0, 0, 0, 140));
		p.fillRect(rect(), shade);
	}

	const auto cover = coverRect();
	auto path = QPainterPath();
	path.addRoundedRect(
		cover,
		colors.md3 ? S(20) : S(16),
		colors.md3 ? S(20) : S(16));
	if (!_cover.isNull()) {
		const auto dpr = devicePixelRatioF();
		const auto target = QSize(
			std::max(1, qRound(cover.width() * dpr)),
			std::max(1, qRound(cover.height() * dpr)));
		if (_coverScaled.isNull() || _coverScaledFor != target) {
			auto scaled = _cover.scaled(
				target,
				Qt::KeepAspectRatioByExpanding,
				Qt::SmoothTransformation);
			if (scaled.size() != target) {
				const auto x = (scaled.width() - target.width()) / 2;
				const auto y = (scaled.height() - target.height()) / 2;
				scaled = scaled.copy(QRect(x, y, target.width(), target.height()));
			}
			_coverScaled = std::move(scaled);
			_coverScaled.setDevicePixelRatio(dpr);
			_coverScaledFor = target;
		}
		p.save();
		p.setClipPath(path);
		p.drawImage(QPointF(cover.topLeft()), _coverScaled);
		p.restore();
	} else {
		p.fillPath(path, colors.md3 ? colors.raised : QColor(255, 255, 255, 28));
		p.setPen(colors.md3 ? colors.sub : QColor(255, 255, 255, 150));
		p.setFont(style::font(S(72), style::FontFlags(), 0)->f);
		p.drawText(cover, Qt::AlignCenter, QString(QChar(0x266B)));
	}

	paintControls(p);
	paintLyrics(p);
	paintQueue(p);
	const auto center = coverRect().topRight() + QPoint(-S(22), S(22));
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(24, 24, 28, 190));
	p.drawEllipse(QPointF(center), S(17), S(17));
	auto pen = QPen(Qt::white);
	pen.setWidthF(S(2));
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	for (auto i = -1; i <= 1; ++i) {
		const auto y = center.y() + i * S(5);
		p.drawLine(center.x() - S(7), y, center.x() - S(5), y);
		p.drawLine(center.x() - S(1), y, center.x() + S(7), y);
	}
	p.restore();
}

void View::paintQueue(QPainter &p) {
	const auto rect = queueRect();
	if (rect.isEmpty()) {
		return;
	}
	const auto colors = ExdPalette();
	const auto radius = S(20);
	auto cardPath = QPainterPath();
	cardPath.addRoundedRect(rect, radius, radius);
	p.save();
	p.fillPath(cardPath, colors.md3 ? colors.card : QColor(255, 255, 255, 18));
	p.setClipPath(cardPath);

	p.setPen(colors.md3 ? colors.fg : QColor(255, 255, 255));
	p.setFont(_subtitleFont->f);
	p.drawText(
		QRect(rect.x() + S(18), rect.y() + S(12), rect.width() - S(36), S(28)),
		Qt::AlignLeft | Qt::AlignVCenter,
		u"Очередь"_q);
	p.setPen(colors.md3 ? colors.sub : QColor(255, 255, 255, 150));
	p.setFont(_timeFont->f);
	p.drawText(
		QRect(rect.x() + S(18), rect.y() + S(12), rect.width() - S(36), S(28)),
		Qt::AlignRight | Qt::AlignVCenter,
		(width() < S(980) && _queueExpanded)
			? u"×"_q
			: QString::number(_queue.size()));

	if (_queue.empty()) {
		p.setPen(colors.md3 ? colors.sub : QColor(255, 255, 255, 140));
		p.setFont(_subtitleFont->f);
		p.drawText(
			QRect(
				rect.x() + S(20),
				rect.y() + S(64),
				rect.width() - S(40),
				rect.height() - S(80)),
			Qt::AlignCenter | Qt::TextWordWrap,
			u"Нет очереди"_q);
		p.restore();
		return;
	}

	const auto top = rect.y() + S(56);
	const auto rowH = S(54);
	const auto visible = queueVisibleRows();
	const auto rowX = rect.x() + S(10);
	const auto rowW = rect.width() - S(20);
	for (auto r = 0; r != visible; ++r) {
		const auto index = _queueScroll + r;
		if (index >= int(_queue.size())) {
			break;
		}
		const auto row = QRect(rowX, top + r * rowH + S(2), rowW, rowH - S(4));
		const auto current = (index == _queueCurrent);
		const auto hovered = (index == _queueOver && !current);
		if (current) {
			auto highlight = QPainterPath();
			highlight.addRoundedRect(row, S(14), S(14));
			p.fillPath(highlight, colors.tonal);
		} else if (hovered) {
			auto highlight = QPainterPath();
			highlight.addRoundedRect(row, S(14), S(14));
			p.fillPath(highlight, colors.raised);
		}

		const auto &entry = _queue[index];
		const auto &title = entry.title;
		const auto &performer = entry.performer;

		const auto iconSize = S(34);
		const auto icon = QRect(
			row.x() + S(8),
			row.y() + (row.height() - iconSize) / 2,
			iconSize,
			iconSize);
		auto iconPath = QPainterPath();
		iconPath.addRoundedRect(icon, S(10), S(10));
		p.fillPath(iconPath, current ? colors.accent : colors.raised);
		p.setPen(current ? colors.onAccent : colors.sub);
		p.setFont(_timeFont->f);
		p.drawText(icon, Qt::AlignCenter, QString(QChar(0x266B)));

		const auto textLeft = icon.right() + S(10);
		const auto &durationText = entry.duration;
		const auto durationW = _timeFont->width(durationText) + S(6);
		const auto textRight = row.right() - S(10) - durationW;
		const auto textW = std::max(textRight - textLeft, S(40));
		p.setPen(colors.md3 ? colors.fg : QColor(255, 255, 255));
		p.setFont(_subtitleFont->f);
		p.drawText(
			QRect(textLeft, row.y() + S(7), textW, S(20)),
			Qt::AlignLeft | Qt::AlignVCenter,
			_subtitleFont->elided(title.isEmpty() ? u"..."_q : title, textW));
		p.setPen(colors.md3 ? colors.sub : QColor(255, 255, 255, 150));
		p.setFont(_timeFont->f);
		p.drawText(
			QRect(textLeft, row.y() + S(27), textW, S(18)),
			Qt::AlignLeft | Qt::AlignVCenter,
			_timeFont->elided(performer, textW));
		p.drawText(
			QRect(row.right() - S(10) - durationW, row.y(), durationW, row.height()),
			Qt::AlignRight | Qt::AlignVCenter,
			durationText);
	}
	p.restore();
}

void View::paintControlsMd3(QPainter &p) {
	const auto colors = ExdPalette();
	const auto cover = coverRect();
	p.setPen(colors.fg);
	p.setFont(_titleFont->f);
	p.drawText(
		QRect(cover.x(), S(326), cover.width(), _titleFont->height),
		Qt::AlignLeft | Qt::AlignVCenter,
		_titleFont->elided(_title, cover.width()));
	p.setPen(colors.sub);
	p.setFont(_subtitleFont->f);
	p.drawText(
		QRect(cover.x(), S(352), cover.width(), _subtitleFont->height),
		Qt::AlignLeft | Qt::AlignVCenter,
		_subtitleFont->elided(_performer, cover.width()));

	const auto slider = sliderRect();
	const auto total = length();
	const auto now = position();
	const auto value = (total > 0)
		? std::clamp(float64(now) / total, 0., 1.)
		: 0.;
	const auto track = slider.height() / 2.;
	const auto handleWidth = S(4);
	const auto handleHeight = (_over == Button::Slider || _seeking)
		? S(24)
		: S(20);
	const auto gap = S(5);
	const auto handleX = slider.x()
		+ int((slider.width() - handleWidth) * value);
	p.setPen(Qt::NoPen);
	const auto activeRight = handleX - gap;
	if (activeRight > slider.x()) {
		p.setBrush(colors.accent);
		p.drawRoundedRect(
			QRectF(slider.x(), slider.y(), activeRight - slider.x(), slider.height()),
			track,
			track);
	}
	const auto inactiveLeft = handleX + handleWidth + gap;
	if (inactiveLeft < slider.x() + slider.width()) {
		p.setBrush(colors.tonal);
		p.drawRoundedRect(
			QRectF(
				inactiveLeft,
				slider.y(),
				slider.x() + slider.width() - inactiveLeft,
				slider.height()),
			track,
			track);
	}
	p.setBrush(colors.accent);
	p.drawRoundedRect(
		QRectF(
			handleX,
			slider.y() + (slider.height() - handleHeight) / 2.,
			handleWidth,
			handleHeight),
		handleWidth / 2.,
		handleWidth / 2.);

	p.setFont(_timeFont->f);
	p.setPen(colors.sub);
	const auto timesTop = slider.y() + slider.height() + S(10);
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignLeft,
		FormatTime(now));
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignRight,
		u"-"_q + FormatTime(total - now));

	const auto paintSkip = [&](QPoint center, bool forward, bool over) {
		p.setPen(Qt::NoPen);
		p.setBrush(over ? colors.tonal : colors.raised);
		p.drawEllipse(QPointF(center), S(26), S(26));
		p.setBrush(colors.fg);
		const auto h = S(7);
		const auto w = S(9);
		const auto dir = forward ? 1 : -1;
		const auto start = center.x() - dir * (w / 2 + S(2));
		auto triangle = QPolygonF();
		triangle << QPointF(start, center.y() - h)
			<< QPointF(start + dir * w, center.y())
			<< QPointF(start, center.y() + h);
		p.drawPolygon(triangle);
		const auto barX = forward
			? (start + w)
			: (start - w - S(2));
		p.drawRoundedRect(
			QRectF(barX, center.y() - h, S(2), 2 * h),
			S(1),
			S(1));
	};
	paintSkip(
		buttonCenter(Button::Previous),
		false,
		_over == Button::Previous);
	paintSkip(buttonCenter(Button::Next), true, _over == Button::Next);

	const auto &settings = Core::App().settings();
	const auto shuffle = (settings.playerOrderMode()
		== Media::OrderMode::Shuffle);
	const auto repeat = settings.playerRepeatMode();
	const auto paintIcon = [&](
			Button button,
			const style::icon &icon,
			bool active) {
		const auto center = buttonCenter(button);
		const auto size = S(44);
		const auto rect = QRect(
			center.x() - size / 2,
			center.y() - size / 2,
			size,
			size);
		if (active || _over == button) {
			p.setPen(Qt::NoPen);
			p.setBrush(active ? colors.tonal : colors.raised);
			p.drawEllipse(rect);
		}
		icon.paintInCenter(
			p,
			rect,
			active ? colors.accent : (_over == button) ? colors.fg : colors.sub);
	};
	paintIcon(Button::Shuffle, st::mediaPlayerShuffleIcon, shuffle);
	paintIcon(
		Button::Repeat,
		(repeat == Media::RepeatMode::One)
			? st::mediaPlayerRepeatOneIcon
			: st::mediaPlayerRepeatButton.icon,
		repeat != Media::RepeatMode::None);
	paintIcon(Button::ShowMessage, st::menuIconShowInChat, false);
	paintIcon(Button::CopyLyrics, st::menuIconCopy, false);

	const auto play = buttonCenter(Button::Play);
	const auto playRadius = S(32);
	p.setPen(Qt::NoPen);
	auto playBg = colors.accent;
	if (_over == Button::Play) {
		playBg = QColor(
			anim::interpolate(playBg.red(), colors.fg.red(), 0.12),
			anim::interpolate(playBg.green(), colors.fg.green(), 0.12),
			anim::interpolate(playBg.blue(), colors.fg.blue(), 0.12));
	}
	p.setBrush(playBg);
	p.drawEllipse(QPointF(play), playRadius, playRadius);
	p.setBrush(colors.onAccent);
	if (Media::Player::ShowPauseIcon(_state.state)) {
		const auto h = S(10);
		p.drawRoundedRect(
			QRectF(play.x() - S(8), play.y() - h, S(5), 2 * h),
			S(2),
			S(2));
		p.drawRoundedRect(
			QRectF(play.x() + S(3), play.y() - h, S(5), 2 * h),
			S(2),
			S(2));
	} else {
		const auto h = S(11);
		auto triangle = QPolygonF();
		triangle << QPointF(play.x() - S(6), play.y() - h)
			<< QPointF(play.x() + S(12), play.y())
			<< QPointF(play.x() - S(6), play.y() + h);
		p.drawPolygon(triangle);
	}
}

void View::paintControls(QPainter &p) {
	if (style::Md3Enabled()) {
		paintControlsMd3(p);
		return;
	}
	const auto cover = coverRect();
	p.setPen(Qt::white);
	p.setFont(_titleFont->f);
	p.drawText(
		QRect(cover.x(), S(328), cover.width(), _titleFont->height),
		Qt::AlignLeft | Qt::AlignVCenter,
		_titleFont->elided(_title, cover.width()));
	p.setPen(QColor(255, 255, 255, 170));
	p.setFont(_subtitleFont->f);
	p.drawText(
		QRect(cover.x(), S(356), cover.width(), _subtitleFont->height),
		Qt::AlignLeft | Qt::AlignVCenter,
		_subtitleFont->elided(_performer, cover.width()));

	const auto slider = sliderRect();
	const auto total = length();
	const auto now = position();
	const auto value = (total > 0)
		? std::clamp(float64(now) / total, 0., 1.)
		: 0.;
	const auto sliderRadius = slider.height() / 2.;
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(255, 255, 255, 60));
	p.drawRoundedRect(slider, sliderRadius, sliderRadius);
	p.setBrush(Qt::white);
	const auto filled = int(slider.width() * value);
	p.drawRoundedRect(
		QRect(slider.x(), slider.y(), filled, slider.height()),
		sliderRadius,
		sliderRadius);
	if (_over == Button::Slider || _seeking) {
		p.drawEllipse(
			QPointF(slider.x() + filled, slider.y() + sliderRadius),
			S(7),
			S(7));
	}
	p.setFont(_timeFont->f);
	p.setPen(QColor(255, 255, 255, 150));
	const auto timesTop = slider.bottom() + S(8);
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignLeft,
		FormatTime(now));
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignRight,
		u"-"_q + FormatTime(total - now));

	const auto paintSkip = [&](QPoint center, bool forward, bool over) {
		p.setBrush(QColor(255, 255, 255, over ? 255 : 210));
		const auto h = S(9);
		const auto w = S(11);
		const auto dir = forward ? 1 : -1;
		for (auto i = 0; i != 2; ++i) {
			const auto start = center.x() - dir * w + dir * i * w;
			auto triangle = QPolygonF();
			triangle << QPointF(start, center.y() - h)
				<< QPointF(start + dir * w, center.y())
				<< QPointF(start, center.y() + h);
			p.drawPolygon(triangle);
		}
		const auto barX = forward
			? (center.x() + w)
			: (center.x() - w - S(3));
		p.drawRect(QRectF(barX, center.y() - h, S(3), 2 * h));
	};
	paintSkip(
		buttonCenter(Button::Previous),
		false,
		_over == Button::Previous);
	paintSkip(buttonCenter(Button::Next), true, _over == Button::Next);

	const auto &settings = Core::App().settings();
	const auto shuffle = (settings.playerOrderMode()
		== Media::OrderMode::Shuffle);
	const auto repeat = settings.playerRepeatMode();
	const auto paintIcon = [&](
			Button button,
			const style::icon &icon,
			bool active) {
		const auto center = buttonCenter(button);
		const auto size = S(36);
		const auto rect = QRect(
			center.x() - size / 2,
			center.y() - size / 2,
			size,
			size);
		if (active || _over == button) {
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(255, 255, 255, active ? 46 : 24));
			p.drawRoundedRect(rect, size / 2., size / 2.);
		}
		icon.paintInCenter(
			p,
			rect,
			QColor(255, 255, 255, (active || _over == button) ? 255 : 170));
	};
	paintIcon(Button::Shuffle, st::mediaPlayerShuffleIcon, shuffle);
	paintIcon(
		Button::Repeat,
		(repeat == Media::RepeatMode::One)
			? st::mediaPlayerRepeatOneIcon
			: st::mediaPlayerRepeatButton.icon,
		repeat != Media::RepeatMode::None);
	paintIcon(Button::ShowMessage, st::menuIconShowInChat, false);
	paintIcon(Button::CopyLyrics, st::menuIconCopy, false);

	const auto play = buttonCenter(Button::Play);
	const auto playRadius = S(30);
	p.setBrush(QColor(255, 255, 255, (_over == Button::Play) ? 255 : 235));
	p.drawEllipse(QPointF(play), playRadius, playRadius);
	p.setBrush(Mix(_wasBottom, _bottom, _colors.value(1.)));
	if (Media::Player::ShowPauseIcon(_state.state)) {
		const auto h = S(11);
		p.drawRoundedRect(
			QRectF(play.x() - S(9), play.y() - h, S(6), 2 * h),
			S(2),
			S(2));
		p.drawRoundedRect(
			QRectF(play.x() + S(3), play.y() - h, S(6), 2 * h),
			S(2),
			S(2));
	} else {
		const auto h = S(12);
		auto triangle = QPolygonF();
		triangle << QPointF(play.x() - S(7), play.y() - h)
			<< QPointF(play.x() + S(13), play.y())
			<< QPointF(play.x() - S(7), play.y() + h);
		p.drawPolygon(triangle);
	}
}

void View::paintLyrics(QPainter &p) {
	const auto rect = lyricsRect();
	const auto colors = ExdPalette();
	if (_lyrics == Lyrics::Loading || _lyrics == Lyrics::None) {
		p.setPen(colors.md3 ? colors.sub : QColor(255, 255, 255, 140));
		p.setFont(_subtitleFont->f);
		p.drawText(
			rect,
			Qt::AlignCenter | Qt::TextWordWrap,
			(_lyrics == Lyrics::Loading)
				? tr::lng_exd_player_lyrics_loading(tr::now)
				: tr::lng_exd_player_lyrics_none(tr::now));
		return;
	}
	layoutLines();
	p.save();
	p.setClipRect(rect);
	const auto synced = (_lyrics == Lyrics::Synced);
	for (auto i = 0; i != int(_lines.size()); ++i) {
		const auto &line = _lines[i];
		const auto top = rect.y() + line.top - int(_scroll);
		if (top + line.height < rect.y() || top > rect.bottom()) {
			continue;
		}
		const auto current = synced && (i == _current);
		const auto passed = synced && (i < _current);
		const auto edge = std::min(
			top + line.height - rect.y(),
			rect.bottom() - top);
		const auto edgeFade = std::clamp(edge / float64(S(48)), 0., 1.);
		const auto alpha = current
			? 255
			: !synced
			? 220
			: passed
			? 90
			: 120;
		if (colors.md3) {
			auto color = (current || !synced) ? colors.fg : colors.sub;
			color.setAlphaF(color.alphaF()
				* (current ? 1. : passed ? 0.6 : 1.)
				* edgeFade);
			p.setPen(color);
		} else {
			p.setPen(QColor(255, 255, 255, int(alpha * edgeFade)));
		}
		p.setFont((current ? _currentFont : _lineFont)->f);
		p.drawText(
			QRect(rect.x(), top, rect.width(), line.height),
			Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
			line.text.isEmpty() ? QString(QChar(0x266A)) : line.text);
	}
	p.restore();
}

} // namespace

void View::contextMenuEvent(QContextMenuEvent *e) {
	const auto items = Extera::Plugins::PlayerMenuItems();
	if (items.empty()) {
		return;
	}
	_pluginMenu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	for (const auto &[id, text] : items) {
		const auto itemId = id;
		_pluginMenu->addAction(text, [=] {
			Extera::Plugins::PlayerMenuClick(itemId);
		});
	}
	_pluginMenu->popup(e->globalPos());
}

class PlayerBox final : public Ui::BoxContent {
public:
	PlayerBox(QWidget*, not_null<Window::SessionController*> controller)
	: _controller(controller) {
		Extera::Plugins::NotifyPlayerShown(true);
	}

	~PlayerBox() {
		Extera::Plugins::NotifyPlayerShown(false);
	}

protected:
	void prepare() override {
		const auto view = Ui::CreateChild<View>(this, _controller);
		view->resizeToWidth(S(760));
		view->moveToLeft(0, 0);
		view->show();
		setStyle(st::exteraPlayerBox);
		setNoContentMargin(true);
		setDimensions(S(760), view->height());
	}

private:
	const not_null<Window::SessionController*> _controller;

};

void Show(not_null<Window::SessionController*> controller) {
	controller->show(Box<PlayerBox>(controller));
}

} // namespace Extera::FullPlayer
