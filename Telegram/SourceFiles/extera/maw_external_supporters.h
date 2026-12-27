#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>
#include <QtCore/QPointer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <utility>

namespace Maw::ExternalSupporters {

// Same bare-ID range as PeerId::kChatTypeMask. Keep users and channels
// separate: their bare IDs are not globally unique.
inline constexpr auto kMaxPeerId = quint64(0xFFFFFFFFFFFFULL);
inline constexpr auto kMaxResponseBytes = 2 * 1024 * 1024;

struct Lists {
	QSet<quint64> users;
	QSet<quint64> channels;

	friend bool operator==(const Lists &, const Lists &) = default;
};

[[nodiscard]] inline std::optional<quint64> ReadId(const QJsonValue &value) {
	if (value.isDouble()) {
		const auto number = value.toDouble();
		if (number > 0 && number <= double(kMaxPeerId)
			&& std::floor(number) == number) {
			return quint64(number);
		}
	} else if (value.isString()) {
		const auto text = value.toString();
		if (text.isEmpty() || text.size() > 15) {
			return std::nullopt;
		}
		for (const auto ch : text) {
			if (ch.unicode() < '0' || ch.unicode() > '9') {
				return std::nullopt;
			}
		}
		auto ok = false;
		const auto id = text.toULongLong(&ok);
		if (ok && id && id <= kMaxPeerId) {
			return id;
		}
	}
	return std::nullopt;
}

// The public compact response is shared by AyuGram Desktop and exteraGram.
// Consume only supporter IDs, never developer/custom badge or donation data.
// An invalid snapshot must not replace the previous valid snapshot.
[[nodiscard]] inline std::optional<Lists> Parse(const QByteArray &bytes) {
	if (bytes.isEmpty() || bytes.size() > kMaxResponseBytes) {
		return std::nullopt;
	}
	const auto document = QJsonDocument::fromJson(bytes);
	if (!document.isObject()) {
		return std::nullopt;
	}
	const auto object = document.object();
	const auto users = object.value(QStringLiteral("supporters"));
	const auto channels = object.value(QStringLiteral("supporterChannels"));
	if (!users.isArray() || !channels.isArray()) {
		return std::nullopt;
	}
	auto result = Lists();
	const auto read = [](const QJsonArray &entries, QSet<quint64> &out) {
		for (const auto &entry : entries) {
			const auto id = ReadId(entry);
			if (!id) {
				return false;
			}
			out.insert(*id);
		}
		return true;
	};
	return (read(users.toArray(), result.users)
		&& read(channels.toArray(), result.channels))
		? std::optional(std::move(result))
		: std::nullopt;
}

// These are the endpoints used by AyuGram Desktop's RCManager.
// A full public snapshot is fetched without any account or viewed-peer IDs.
// A failed or invalid response falls back once, keeping the last good data
// if both servers are unavailable.
class Fetcher final {
public:
	~Fetcher() {
		cancel();
	}

	void setEnabled(
			bool enabled,
			QNetworkAccessManager *manager,
			std::function<void()> changed) {
		if (_enabled == enabled) {
			return;
		}
		_enabled = enabled;
		if (enabled) {
			refresh(manager, std::move(changed));
		} else {
			cancel();
			if (!_lists.users.isEmpty() || !_lists.channels.isEmpty()) {
				_lists = {};
				changed();
			}
		}
	}

	void refresh(
			QNetworkAccessManager *manager,
			std::function<void()> changed) {
		if (_enabled && !_reply && manager) {
			request(manager, false, std::move(changed));
		}
	}

	[[nodiscard]] const Lists &lists() const {
		return _lists;
	}

private:
	void cancel() {
		if (const auto reply = _reply.data()) {
			_reply = nullptr;
			reply->abort();
			reply->deleteLater();
		}
	}

	void request(
			QNetworkAccessManager *manager,
			bool fallback,
			std::function<void()> changed) {
		auto request = QNetworkRequest(QUrl(QString::fromLatin1(fallback
			? "https://api.exteragram.app/api/v1/profiles/compact"
			: "https://update.ayugram.one/rc/current/desktop2")));
		request.setRawHeader("Accept", "application/json");
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			QNetworkRequest::ManualRedirectPolicy);
		request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
			QNetworkRequest::Manual);
		request.setTransferTimeout(15000);
		const auto reply = manager->get(request);
		_reply = reply;
		reply->setReadBufferSize(kMaxResponseBytes + 1);
		QObject::connect(reply, &QNetworkReply::readyRead, &_context, [=] {
			if (reply->bytesAvailable() > kMaxResponseBytes) {
				reply->abort();
			}
		});
		QObject::connect(reply, &QNetworkReply::finished, &_context,
			[this, manager, reply, fallback, changed = std::move(changed)] {
			reply->deleteLater();
			if (_reply != reply) {
				return;
			}
			_reply = nullptr;
			if (!_enabled) {
				return;
			}
			const auto status = reply->attribute(
				QNetworkRequest::HttpStatusCodeAttribute).toInt();
			auto parsed = (reply->error() == QNetworkReply::NoError
					&& status == 200)
				? Parse(reply->read(kMaxResponseBytes + 1))
				: std::nullopt;
			if (parsed) {
				if (_lists != *parsed) {
					_lists = std::move(*parsed);
					changed();
				}
			} else if (!fallback) {
				this->request(manager, true, changed);
			}
		});
	}

	QObject _context;
	QPointer<QNetworkReply> _reply;
	bool _enabled = false;
	Lists _lists;
};

// Rounded paper-plane silhouette, inspired by AyuGram Desktop's
// extera supporter insignia. Vector path drawn in the current theme color.
inline void PaintArrow(QPainter &p, const QRectF &rect, const QColor &color) {
	if (rect.isEmpty()) {
		return;
	}
	const auto side = std::min(rect.width(), rect.height());
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	p.translate(rect.center() - QPointF(side / 2., side / 2.));
	p.scale(side / 24., side / 24.);
	p.setPen(Qt::NoPen);
	p.setBrush(color);
	QPainterPath path;
	path.moveTo(4.0, 9.4);
	path.lineTo(19.2, 4.0);
	path.cubicTo(20.3, 3.6, 21.0, 4.4, 20.6, 5.5);
	path.lineTo(15.1, 20.0);
	path.cubicTo(14.7, 21.1, 13.5, 21.1, 13.0, 20.0);
	path.cubicTo(10.9, 15.6, 9.3, 13.8, 4.0, 11.6);
	path.cubicTo(2.8, 11.1, 2.8, 9.8, 4.0, 9.4);
	path.closeSubpath();
	p.drawPath(path);
	p.restore();
}

} // namespace Maw::ExternalSupporters
