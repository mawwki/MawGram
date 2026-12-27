// Standalone Qt 6 test:
// c++ -std=c++20 -fPIC -ITelegram/SourceFiles tests/test_external_supporter_badges.cpp $(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Network) -o /tmp/supporter-test
// /tmp/supporter-test
#include "extera/maw_external_supporters.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtGui/QImage>

#include <cassert>
#include <cstring>
#include <deque>
#include <iostream>
#include <vector>

using namespace Maw::ExternalSupporters;

namespace {

class FakeReply final : public QNetworkReply {
public:
	FakeReply(
			QNetworkAccessManager::Operation operation,
			const QNetworkRequest &request,
			int status,
			QByteArray payload,
			QObject *parent)
	: QNetworkReply(parent)
	, _payload(std::move(payload)) {
		setOperation(operation);
		setRequest(request);
		setUrl(request.url());
		setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
		open(QIODevice::ReadOnly);
		QTimer::singleShot(0, this, [this] {
			if (!isFinished()) {
				emit readyRead();
				if (!isFinished()) {
					setFinished(true);
					emit finished();
				}
			}
		});
	}

	void abort() override {
		if (!isFinished()) {
			setError(OperationCanceledError, QStringLiteral("cancelled"));
			setFinished(true);
			emit finished();
		}
	}

	qint64 bytesAvailable() const override {
		return _payload.size() - _offset + QNetworkReply::bytesAvailable();
	}

protected:
	qint64 readData(char *data, qint64 maxSize) override {
		const auto size = std::min(maxSize, qint64(_payload.size() - _offset));
		if (size <= 0) {
			return -1;
		}
		std::memcpy(data, _payload.constData() + _offset, size_t(size));
		_offset += size;
		return size;
	}

private:
	QByteArray _payload;
	qint64 _offset = 0;
};

class FakeManager final : public QNetworkAccessManager {
public:
	std::deque<std::pair<int, QByteArray>> responses;
	std::vector<QNetworkRequest> requests;

protected:
	QNetworkReply *createRequest(
			Operation operation,
			const QNetworkRequest &request,
			QIODevice *outgoing = nullptr) override {
		assert(operation == GetOperation && !outgoing);
		assert(!responses.empty());
		requests.push_back(request);
		auto [status, payload] = std::move(responses.front());
		responses.pop_front();
		return new FakeReply(
			operation, request, status, std::move(payload), this);
	}
};

void Drain() {
	for (auto i = 0; i != 10; ++i) {
		QCoreApplication::processEvents();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
}

void TestParse() {
	const auto data = Parse(R"({
		"supporters":[1,"2",2,3],
		"supporterChannels":["1",4],
		"developers":[99],
		"customBadges":[{"id":98}]
	})");
	assert(data);
	assert((data->users == QSet<quint64>{1,2,3}));
	assert((data->channels == QSet<quint64>{1,4}));
	assert(Parse(R"({"supporters":[],"supporterChannels":[]})"));
	for (const auto invalid : {
			"",
			"[]",
			"{}",
			R"({"supporters":[]})",
			R"({"supporters":{},"supporterChannels":[]})",
			R"({"supporters":[0],"supporterChannels":[]})",
			R"({"supporters":[-1],"supporterChannels":[]})",
			R"({"supporters":[1.25],"supporterChannels":[]})",
			R"({"supporters":[true],"supporterChannels":[]})",
			R"({"supporters":["1e2"],"supporterChannels":[]})",
			R"({"supporters":[" 1"],"supporterChannels":[]})",
			R"({"supporters":[281474976710656],"supporterChannels":[]})",
			R"({"supporters":[2],"supporterChannels":["-1"]})",
		}) {
		assert(!Parse(invalid));
	}
	assert(!Parse(QByteArray(kMaxResponseBytes + 1, ' ')));
	assert(ReadId(QJsonValue(QStringLiteral("281474976710655"))) == kMaxPeerId);
}

void TestFetch() {
	FakeManager manager;
	Fetcher fetcher;
	auto changes = 0;
	const auto changed = [&] { ++changes; };
	const auto good = QByteArray(R"({"supporters":[10],"supporterChannels":[20]})");
	const auto empty = QByteArray(R"({"supporters":[],"supporterChannels":[]})");
	fetcher.refresh(&manager, changed);
	assert(manager.requests.empty());

	manager.responses = {{200, "{}"}, {200, good}};
	fetcher.setEnabled(true, &manager, changed);
	fetcher.refresh(&manager, changed); // Coalesce overlapping refreshes.
	Drain();
	assert(manager.requests.size() == 2 && changes == 1);
	assert(manager.requests[0].url().host() == QStringLiteral("update.ayugram.one"));
	assert(manager.requests[1].url().host() == QStringLiteral("api.exteragram.app"));
	for (const auto &request : manager.requests) {
		assert(request.url().scheme() == QStringLiteral("https"));
		assert(!request.url().hasQuery());
		assert(!request.hasRawHeader("Authorization"));
		assert(request.attribute(QNetworkRequest::CookieLoadControlAttribute)
			== QNetworkRequest::Manual);
		assert(request.attribute(QNetworkRequest::CookieSaveControlAttribute)
			== QNetworkRequest::Manual);
		assert(request.attribute(QNetworkRequest::AuthenticationReuseAttribute)
			== QNetworkRequest::Manual);
	}
	assert(fetcher.lists().users.contains(10));
	assert(fetcher.lists().channels.contains(20));

	manager.responses = {{503, good}, {200, "invalid"}};
	fetcher.refresh(&manager, changed);
	Drain();
	assert(changes == 1 && fetcher.lists().users.contains(10));

	manager.responses = {{200, good}};
	fetcher.refresh(&manager, changed);
	Drain();
	assert(changes == 1);

	manager.responses = {{200, empty}};
	fetcher.refresh(&manager, changed);
	Drain();
	assert(changes == 2 && fetcher.lists().users.isEmpty());

	manager.responses = {{200, good}};
	fetcher.refresh(&manager, changed);
	fetcher.setEnabled(false, &manager, changed);
	const auto count = manager.requests.size();
	Drain();
	assert(manager.requests.size() == count);
	assert(fetcher.lists().users.isEmpty() && changes == 2);
	fetcher.refresh(&manager, changed);
	assert(manager.requests.size() == count);

	manager.responses = {
		{200, QByteArray(kMaxResponseBytes + 1, ' ')}, {200, good}};
	fetcher.setEnabled(true, &manager, changed);
	Drain();
	assert(changes == 3 && fetcher.lists().users.contains(10));
	fetcher.setEnabled(false, &manager, changed);
	assert(changes == 4 && fetcher.lists().users.isEmpty());
}

void TestPaint() {
	for (const auto size : {12, 24, 48, 96}) {
		for (const auto color : {QColor(30, 90, 160), QColor(150, 210, 255)}) {
			auto image = QImage(size + 6, size + 6, QImage::Format_ARGB32_Premultiplied);
			image.fill(Qt::transparent);
			QPainter painter(&image);
			const auto before = painter.transform();
			PaintArrow(painter, QRectF(3, 3, size, size), color);
			assert(painter.transform() == before);
			painter.end();
			auto painted = 0;
			for (auto y = 0; y != image.height(); ++y) {
				for (auto x = 0; x != image.width(); ++x) {
					if (image.pixelColor(x,y).alpha() == 0) {
						continue;
					}
					assert(x >= 3 && y >= 3 && x < size + 3 && y < size + 3);
					++painted;
				}
			}
			assert(painted > size * size / 10 && painted < size * size / 2);
			assert(image.pixelColor(size * 2 / 3 + 3, size / 3 + 3).alpha() > 0);
		}
	}
}

} // namespace

int main(int argc, char **argv) {
	QCoreApplication app(argc, argv);
	TestParse();
	TestFetch();
	TestPaint();
	std::cout << "Supporter parser, network lifecycle and 8 vector rendering cases passed.\n";
}
