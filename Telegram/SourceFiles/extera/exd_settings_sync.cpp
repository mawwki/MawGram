#include "extera/exd_settings_sync.h"

#include "apiwrap.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "extera/extera_config.h"
#include "main/main_session.h"
#include "settings.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>

#include <zlib.h>

namespace Exd::SettingsSync {
namespace {

const auto kBot = u"MawGram_bot"_q;
const auto kCountKey = u"exd_settings"_q;
const auto kChunkPrefix = u"exd_settings_"_q;
const auto kUpdatedKey = u"exd_settings_updated"_q;
const auto kEncodingKey = u"exd_settings_encoding"_q;
const auto kEncoding = u"qz_base64_v1"_q;
// Cloud storage is untrusted, so keep chunk metadata, the encoded payload
// and the decompressed result within bounds that are generous for real
// backups but safe against corrupt or hostile values.
constexpr auto kChunkSize = 3000;
constexpr auto kMaxChunkCount = 512;
constexpr auto kMaxEncodedBytes = kMaxChunkCount * kChunkSize;
constexpr auto kMaxStorageResponseBytes = kMaxEncodedBytes + 128 * 1024;
constexpr auto kMaxCompressedBytes = 1024 * 1024;
constexpr auto kMaxUncompressedBytes = 4 * 1024 * 1024;
constexpr auto kMaxPresetCount = 64;
constexpr auto kMaxPresetNameLength = 128;
constexpr auto kAutoSyncDelay = 15 * crl::time(1000);

using Done = Fn<void(QString error)>;
using Values = Fn<void(QJsonObject values, QString error)>;

[[nodiscard]] bool IsLocalKey(const QString &key) {
	return key.startsWith(u"exd_sync_"_q)
		|| (key == u"install_conf"_q)
		|| (key == u"md3_intro_shown"_q)
		|| (key == u"maw_installed_tag"_q)
		|| (key == u"exd_update_skip"_q)
		|| key.startsWith(u"migrated_"_q)
		|| key.startsWith(u"maw_migrated_"_q);
}

[[nodiscard]] bool IsSecretKey(const QString &key) {
	const auto lower = key.toLower();
	for (const auto &part : {
			u"token"_q,
			u"secret"_q,
			u"password"_q,
			u"api_key"_q,
			u"apikey"_q,
			u"_key"_q }) {
		if (lower.contains(part)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsValidPresetName(const QString &name) {
	return !name.isEmpty() && name.size() <= kMaxPresetNameLength;
}

[[nodiscard]] bool AreValidPresets(const QJsonObject &presets) {
	for (auto i = presets.begin(); i != presets.end(); ++i) {
		if (!IsValidPresetName(i.key()) || !i.value().isObject()) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool IsBase64Payload(const QString &payload) {
	for (const auto ch : payload) {
		const auto u = ch.unicode();
		const auto valid = (u >= 'A' && u <= 'Z')
			|| (u >= 'a' && u <= 'z')
			|| (u >= '0' && u <= '9')
			|| u == '+'
			|| u == '/'
			|| u == '=';
		if (!valid) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool DecodeBase64Payload(
		const QString &payload,
		QByteArray *compressed) {
	if (payload.isEmpty()
		|| payload.size() > kMaxEncodedBytes
		|| !IsBase64Payload(payload)) {
		return false;
	}
	const auto decoded = QByteArray::fromBase64Encoding(
		payload.toLatin1(),
		QByteArray::Base64Encoding
			| QByteArray::AbortOnBase64DecodingErrors);
	if (!decoded
		|| decoded.decoded.isEmpty()
		|| decoded.decoded.size() > kMaxCompressedBytes) {
		return false;
	}
	*compressed = decoded.decoded;
	return true;
}

[[nodiscard]] bool DecompressPayload(
		const QByteArray &compressed,
		QByteArray *result) {
	// qCompress() prepends the uncompressed size as a big-endian quint32
	// before the zlib stream. Validate it before allocating memory and
	// decompress into a buffer of the declared size, so a corrupt header or
	// a stream that expands beyond the limit is rejected without growing.
	if (compressed.size() < 8 || compressed.size() > kMaxCompressedBytes) {
		return false;
	}
	const auto data = reinterpret_cast<const uchar*>(compressed.constData());
	const auto expected = (quint32(data[0]) << 24)
		| (quint32(data[1]) << 16)
		| (quint32(data[2]) << 8)
		| quint32(data[3]);
	if (expected == 0 || expected > quint32(kMaxUncompressedBytes)) {
		return false;
	}
	auto output = QByteArray(int(expected), char(0));
	auto size = uLongf(expected);
	const auto status = ::uncompress(
		reinterpret_cast<Bytef*>(output.data()),
		&size,
		reinterpret_cast<const Bytef*>(data + 4),
		uLong(compressed.size() - 4));
	if (status != Z_OK || size != expected) {
		return false;
	}
	*result = output;
	return true;
}

[[nodiscard]] bool ParsePayload(
		const QByteArray &json,
		QJsonObject *settings,
		QJsonObject *presets) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(json, &error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) {
		return false;
	}
	const auto object = document.object();
	if (object.isEmpty()) {
		return false;
	}
	const auto version = object.value(u"v"_q);
	if (!version.isUndefined()
		&& (!version.isDouble() || version.toDouble() != 1.)) {
		return false;
	}
	const auto settingsValue = object.value(u"settings"_q);
	const auto presetsValue = object.value(u"presets"_q);
	if ((!settingsValue.isUndefined() && !settingsValue.isObject())
		|| (!presetsValue.isUndefined() && !presetsValue.isObject())
		|| (settingsValue.isUndefined() && presetsValue.isUndefined())) {
		return false;
	}
	*settings = settingsValue.toObject();
	*presets = presetsValue.toObject();
	return true;
}

[[nodiscard]] QString PresetsPath() {
	return cWorkingDir() + u"tdata/exd_presets.json"_q;
}

[[nodiscard]] QJsonObject ReadPresets() {
	auto file = QFile(PresetsPath());
	if (!file.open(QIODevice::ReadOnly)) {
		return QJsonObject();
	}
	return QJsonDocument::fromJson(file.readAll()).object();
}

void WritePresets(const QJsonObject &presets) {
	QDir().mkpath(QFileInfo(PresetsPath()).absolutePath());
	auto file = QSaveFile(PresetsPath());
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		const auto bytes = QJsonDocument(presets).toJson(QJsonDocument::Compact);
		if (file.write(bytes) == bytes.size()) {
			file.commit();
		} else {
			file.cancelWriting();
		}
	}
}

[[nodiscard]] QJsonObject CurrentSettings(bool includeSecrets) {
	auto result = QJsonDocument::fromJson(
		Extera::Config::Instance().exportJson()).object();
	for (const auto &key : result.keys()) {
		if (IsLocalKey(key) || (!includeSecrets && IsSecretKey(key))) {
			result.remove(key);
		}
	}
	return result;
}

void ApplySettings(const QJsonObject &settings) {
	auto filtered = QJsonObject();
	for (auto i = settings.begin(); i != settings.end(); ++i) {
		if (!IsLocalKey(i.key())) {
			filtered.insert(i.key(), i.value());
		}
	}
	Extera::Config::Instance().importJson(
		QJsonDocument(filtered).toJson(QJsonDocument::Compact));
}

void WithBot(
		not_null<Main::Session*> session,
		Fn<void(UserData*)> done) {
	if (const auto peer = session->data().peerByUsername(kBot)) {
		done(peer->asUser());
		return;
	}
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(kBot),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		session->data().processUsers(result.data().vusers());
		session->data().processChats(result.data().vchats());
		const auto peer = session->data().peerLoaded(
			peerFromMTP(result.data().vpeer()));
		done(peer ? peer->asUser() : nullptr);
	}).fail([=] {
		done(nullptr);
	}).send();
}

void Invoke(
		not_null<Main::Session*> session,
		const QString &method,
		const QJsonDocument &params,
		Fn<void(QByteArray data, QString error)> done) {
	WithBot(session, [=](UserData *bot) {
		if (!bot) {
			done(QByteArray(), u"BOT_NOT_FOUND"_q);
			return;
		}
		session->api().request(MTPbots_InvokeWebViewCustomMethod(
			bot->inputUser(),
			MTP_string(method),
			MTP_dataJSON(MTP_bytes(params.toJson(QJsonDocument::Compact)))
		)).done([=](const MTPDataJSON &result) {
			done(result.data().vdata().v, QString());
		}).fail([=](const MTP::Error &error) {
			done(QByteArray(), error.type());
		}).send();
	});
}

void SetValue(
		not_null<Main::Session*> session,
		const QString &key,
		const QString &value,
		Done done) {
	Invoke(session, u"saveStorageValue"_q, QJsonDocument(QJsonObject{
		{ u"key"_q, key },
		{ u"value"_q, value },
	}), [=](QByteArray, QString error) {
		done(error);
	});
}

void GetValues(
		not_null<Main::Session*> session,
		const QStringList &keys,
		Values done) {
	auto list = QJsonArray();
	for (const auto &key : keys) {
		list.push_back(key);
	}
	Invoke(session, u"getStorageValues"_q, QJsonDocument(QJsonObject{
		{ u"keys"_q, list },
	}), [=](QByteArray data, QString error) {
		if (!error.isEmpty()) {
			done(QJsonObject(), error);
			return;
		} else if (data.size() > kMaxStorageResponseBytes) {
			done(QJsonObject(), u"PAYLOAD_TOO_LARGE"_q);
			return;
		}
		const auto parsed = QJsonDocument::fromJson(data);
		if (!parsed.isObject()) {
			done(QJsonObject(), u"BAD_PAYLOAD"_q);
			return;
		}
		done(parsed.object(), QString());
	});
}

void UploadChunks(
		not_null<Main::Session*> session,
		QString payload,
		int index,
		int count,
		TimeId date,
		Done done) {
	if (count <= 0 || index < 0 || index > count) {
		done(u"BAD_PAYLOAD"_q);
		return;
	} else if (count > kMaxChunkCount) {
		done(u"TOO_MANY_CHUNKS"_q);
		return;
	} else if (payload.size() > kMaxEncodedBytes) {
		done(u"PAYLOAD_TOO_LARGE"_q);
		return;
	}
	if (index == count) {
		SetValue(session, kEncodingKey, kEncoding, [=](QString error) {
			if (!error.isEmpty()) {
				done(error);
				return;
			}
			SetValue(session, kCountKey, QString::number(count), [=](
					QString error) {
				if (!error.isEmpty()) {
					done(error);
					return;
				}
				SetValue(
					session,
					kUpdatedKey,
					QString::number(date),
					[=](QString error) {
						if (error.isEmpty()) {
							Extera::Config::Instance().setInt(
								u"exd_sync_date"_q,
								int(date));
						}
						done(error);
					});
			});
		});
		return;
	}
	const auto chunk = payload.mid(index * kChunkSize, kChunkSize);
	SetValue(
		session,
		kChunkPrefix + QString::number(index),
		chunk,
		[=](QString error) {
			if (!error.isEmpty()) {
				done(error);
				return;
			}
			UploadChunks(session, payload, index + 1, count, date, done);
		});
}

void FetchChunks(
		not_null<Main::Session*> session,
		int count,
		Fn<void(QString payload, QString error)> done) {
	if (count <= 0 || count > kMaxChunkCount) {
		done(
			QString(),
			(count > kMaxChunkCount)
				? u"TOO_MANY_CHUNKS"_q
				: u"BAD_PAYLOAD"_q);
		return;
	}
	auto keys = QStringList();
	keys.reserve(count);
	for (auto i = 0; i != count; ++i) {
		keys.push_back(kChunkPrefix + QString::number(i));
	}
	GetValues(session, keys, [=](QJsonObject values, QString error) {
		if (!error.isEmpty()) {
			done(QString(), error);
			return;
		}
		auto result = QString();
		result.reserve(count * kChunkSize);
		for (auto i = 0; i != count; ++i) {
			const auto key = keys[i];
			if (!values.contains(key)) {
				done(QString(), u"CHUNK_MISSING"_q);
				return;
			}
			const auto value = values.value(key);
			if (!value.isString()) {
				done(QString(), u"BAD_CHUNK"_q);
				return;
			}
			const auto chunk = value.toString();
			if (chunk.isEmpty() || chunk.size() > kChunkSize) {
				done(QString(), u"BAD_CHUNK"_q);
				return;
			} else if (i + 1 < count && chunk.size() != kChunkSize) {
				done(QString(), u"BAD_CHUNK"_q);
				return;
			} else if (result.size() + chunk.size() > kMaxEncodedBytes) {
				done(QString(), u"PAYLOAD_TOO_LARGE"_q);
				return;
			}
			result += chunk;
		}
		done(result, QString());
	});
}

[[nodiscard]] base::flat_set<not_null<Main::Session*>> &Started() {
	static auto result = base::flat_set<not_null<Main::Session*>>();
	return result;
}

} // namespace

TimeId LocalDate() {
	return TimeId(Extera::Int(u"exd_sync_date"_q));
}

void FetchCloudDate(
		not_null<Main::Session*> session,
		Fn<void(TimeId date, QString error)> done) {
	GetValues(session, { kUpdatedKey }, [=](
			QJsonObject values,
			QString error) {
		done(
			error.isEmpty()
				? TimeId(values.value(kUpdatedKey).toString().toLongLong())
				: TimeId(),
			error);
	});
}

void Upload(not_null<Main::Session*> session, Done done) {
	const auto presets = ReadPresets();
	if (presets.size() > kMaxPresetCount) {
		done(u"TOO_MANY_PRESETS"_q);
		return;
	} else if (!AreValidPresets(presets)) {
		done(u"BAD_PAYLOAD"_q);
		return;
	}
	const auto payload = QJsonObject{
		{ u"v"_q, 1 },
		{ u"settings"_q, CurrentSettings(Extera::Bool(u"exd_sync_keys"_q)) },
		{ u"presets"_q, presets },
	};
	const auto json = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	if (json.size() > kMaxUncompressedBytes) {
		done(u"PAYLOAD_TOO_LARGE"_q);
		return;
	}
	const auto compressed = qCompress(json, 9);
	if (compressed.size() > kMaxCompressedBytes) {
		done(u"PAYLOAD_TOO_LARGE"_q);
		return;
	}
	const auto encoded = QString::fromLatin1(compressed.toBase64());
	const auto count = int((encoded.size() + kChunkSize - 1) / kChunkSize);
	if (count <= 0) {
		done(u"BAD_PAYLOAD"_q);
		return;
	} else if (count > kMaxChunkCount) {
		done(u"TOO_MANY_CHUNKS"_q);
		return;
	} else if (encoded.size() > kMaxEncodedBytes) {
		done(u"PAYLOAD_TOO_LARGE"_q);
		return;
	}
	UploadChunks(session, encoded, 0, count, base::unixtime::now(), done);
}

void Restore(not_null<Main::Session*> session, Done done) {
	GetValues(session, { kCountKey, kEncodingKey }, [=](
			QJsonObject values,
			QString error) {
		if (!error.isEmpty()) {
			done(error);
			return;
		}
		const auto countString = values.value(kCountKey).toString();
		auto countOk = false;
		const auto count = countString.toInt(&countOk);
		if (countString.isEmpty()) {
			done(u"NO_BACKUP"_q);
			return;
		} else if (!countOk) {
			done(u"BAD_PAYLOAD"_q);
			return;
		} else if (count <= 0) {
			done(u"NO_BACKUP"_q);
			return;
		} else if (values.value(kEncodingKey).toString() != kEncoding) {
			done(u"BAD_ENCODING"_q);
			return;
		} else if (count > kMaxChunkCount) {
			done(u"TOO_MANY_CHUNKS"_q);
			return;
		}
		FetchChunks(session, count, [=](QString payload, QString error) {
			if (!error.isEmpty()) {
				done(error);
				return;
			}
			auto compressed = QByteArray();
			if (!DecodeBase64Payload(payload, &compressed)) {
				done(u"BAD_PAYLOAD"_q);
				return;
			}
			auto json = QByteArray();
			if (!DecompressPayload(compressed, &json)) {
				done(u"BAD_PAYLOAD"_q);
				return;
			}
			auto settings = QJsonObject();
			auto remote = QJsonObject();
			if (!ParsePayload(json, &settings, &remote)) {
				done(u"BAD_PAYLOAD"_q);
				return;
			}
			if (remote.size() > kMaxPresetCount) {
				done(u"TOO_MANY_PRESETS"_q);
				return;
			} else if (!AreValidPresets(remote)) {
				done(u"BAD_PAYLOAD"_q);
				return;
			}
			auto presets = ReadPresets();
			for (auto i = remote.begin(); i != remote.end(); ++i) {
				presets.insert(i.key(), i.value());
			}
			if (presets.size() > kMaxPresetCount) {
				done(u"TOO_MANY_PRESETS"_q);
				return;
			}
			ApplySettings(settings);
			WritePresets(presets);
			done(QString());
		});
	});
}

void Clear(not_null<Main::Session*> session, Done done) {
	Invoke(session, u"getStorageKeys"_q, QJsonDocument(QJsonObject()), [=](
			QByteArray data,
			QString error) {
		if (!error.isEmpty()) {
			done(error);
			return;
		}
		auto keys = QJsonArray();
		for (const auto &value : QJsonDocument::fromJson(data).array()) {
			const auto key = value.toString();
			if (key.startsWith(kCountKey)) {
				keys.push_back(key);
			}
		}
		if (keys.isEmpty()) {
			done(u"NO_BACKUP"_q);
			return;
		}
		Invoke(session, u"deleteStorageValues"_q, QJsonDocument(QJsonObject{
			{ u"keys"_q, keys },
		}), [=](QByteArray, QString error) {
			done(error);
		});
	});
}

void Start(not_null<Main::Session*> session) {
	if (Started().contains(session)) {
		return;
	}
	Started().emplace(session);
	const auto timer = session->lifetime().make_state<base::Timer>([=] {
		if (Extera::Bool(u"exd_sync_auto"_q)) {
			Upload(session, [](QString) {});
		}
	});
	Extera::Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return !IsLocalKey(key);
	}) | rpl::on_next([=](const QString &) {
		if (Extera::Bool(u"exd_sync_auto"_q)) {
			timer->callOnce(kAutoSyncDelay);
		}
	}, session->lifetime());
	session->lifetime().add([=] {
		Started().remove(session);
	});
}

QStringList Presets() {
	auto result = ReadPresets().keys();
	result.sort(Qt::CaseInsensitive);
	return result;
}

void SavePreset(const QString &name) {
	if (!IsValidPresetName(name)) {
		return;
	}
	auto presets = ReadPresets();
	if (presets.size() > kMaxPresetCount
		|| (!presets.contains(name) && presets.size() >= kMaxPresetCount)) {
		return;
	}
	presets.insert(name, CurrentSettings(false));
	WritePresets(presets);
	Extera::Config::Instance().setInt(
		u"exd_presets_changed"_q,
		int(base::unixtime::now()));
}

bool ApplyPreset(const QString &name) {
	const auto presets = ReadPresets();
	if (!presets.contains(name)) {
		return false;
	}
	const auto value = presets.value(name);
	if (!value.isObject()) {
		return false;
	}
	ApplySettings(value.toObject());
	return true;
}

void DeletePreset(const QString &name) {
	auto presets = ReadPresets();
	presets.remove(name);
	WritePresets(presets);
	Extera::Config::Instance().setInt(
		u"exd_presets_changed"_q,
		int(base::unixtime::now()));
}

} // namespace Exd::SettingsSync
