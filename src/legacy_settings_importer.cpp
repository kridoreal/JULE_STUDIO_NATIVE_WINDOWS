#include "legacy_settings_importer.h"

#include "settings_store.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUuid>

#include <cmath>
#include <stdexcept>
#include <utility>

namespace jule {
namespace {

constexpr qint64 kMaximumLegacyFileBytes = 16 * 1024 * 1024;
constexpr int kMaximumTargetGoal = 1000000000;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

QJsonObject parseObject(const QByteArray &contents, const QString &description)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(contents, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        fail(description + " is not valid JSON.");
    }
    return document.object();
}

QString readLegacyString(const QJsonObject &values, const QString &key)
{
    const QJsonValue value = values.value(key);
    if (!value.isString()) {
        fail("Legacy account configuration contains an invalid field.");
    }
    return value.toString().trimmed();
}

void setImportedString(
    const QJsonObject &values,
    const QString &key,
    QString &destination,
    int &importedFields)
{
    if (!values.contains(key)) return;
    const QString value = readLegacyString(values, key);
    if (value.isEmpty()) return;
    destination = value;
    ++importedFields;
}

int parseTargetGoal(const QString &value)
{
    bool converted = false;
    const qlonglong number = value.trimmed().toLongLong(&converted, 10);
    if (!converted || number < 0 || number > kMaximumTargetGoal) {
        fail("Legacy account configuration contains an invalid field.");
    }
    return static_cast<int>(number);
}

QString makeBackupPath(const QString &settingsPath)
{
    return settingsPath + ".backup-" +
        QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") +
        "-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool settingsEqual(const AppSettings &left, const AppSettings &right)
{
    return left.tiktokUsername == right.tiktokUsername &&
        left.ytChannelLiveId == right.ytChannelLiveId &&
        left.ytChannelLiveOwner == right.ytChannelLiveOwner &&
        left.ytTargetGoal == right.ytTargetGoal &&
        left.aiChatResponsesEnabled == right.aiChatResponsesEnabled &&
        left.geminiModel == right.geminiModel &&
        left.geminiTtsVoice == right.geminiTtsVoice &&
        left.voiceSpeed == right.voiceSpeed &&
        left.ttsSettings == right.ttsSettings &&
        left.singerSettings == right.singerSettings;
}

void applySupportedValues(
    const QJsonObject &values,
    AppSettings &settings,
    int &importedFields)
{
    setImportedString(
        values, "TIKTOK_USERNAME", settings.tiktokUsername, importedFields);
    setImportedString(
        values, "YT_CHANNEL_LIVE_ID", settings.ytChannelLiveId, importedFields);
    setImportedString(
        values, "YT_CHANNEL_LIVE_OWNER", settings.ytChannelLiveOwner, importedFields);

    if (values.contains("YT_TARGET_GOAL")) {
        const QString value = readLegacyString(values, "YT_TARGET_GOAL");
        if (!value.isEmpty()) {
            settings.ytTargetGoal = parseTargetGoal(value);
            ++importedFields;
        }
    }

    if (values.contains("AI_CHAT_RESPONSES_ENABLED")) {
        const QString value =
            readLegacyString(values, "AI_CHAT_RESPONSES_ENABLED").toLower();
        if (!value.isEmpty()) {
            if (value != "true" && value != "false" &&
                value != "1" && value != "0") {
                fail("Legacy account configuration contains an invalid field.");
            }
            settings.aiChatResponsesEnabled = value == "true" || value == "1";
            ++importedFields;
        }
    }

    if (values.contains("GEMINI_MODEL")) {
        const QString value = readLegacyString(values, "GEMINI_MODEL");
        if (value == "gemini-3.5-flash-lite" ||
            value == "gemini-2.5-flash" ||
            value == "gemini-2.5-pro") {
            settings.geminiModel = value;
            ++importedFields;
        }
    }

    if (values.contains("GEMINI_TTS_VOICE")) {
        const QString value = readLegacyString(values, "GEMINI_TTS_VOICE");
        const QStringList supportedVoices = {
            "Zephyr", "Puck", "Charon", "Kore", "Fenrir", "Leda", "Orus", "Aoede",
            "Callirrhoe", "Autonoe", "Enceladus", "Iapetus", "Umbriel", "Algieba",
            "Despina", "Erinome", "Algenib", "Rasalgethi", "Laomedeia", "Achernar",
            "Alnilam", "Schedar", "Gacrux", "Pulcherrima", "Achird",
            "Zubenelgenubi", "Vindemiatrix", "Sadachbia", "Sadaltager", "Sulafat"
        };
        if (supportedVoices.contains(value)) {
            settings.geminiTtsVoice = value;
            ++importedFields;
        }
    }

    if (values.contains("VOICE_SPEED")) {
        const QString value = readLegacyString(values, "VOICE_SPEED");
        if (value == "slow" || value == "normal" || value == "fast") {
            settings.voiceSpeed = value;
            ++importedFields;
        }
    }
}

} // namespace

LegacySettingsImportResult LegacySettingsImporter::importFile(
    const QString &legacyFilePath,
    const QString &settingsFilePath,
    bool dryRun)
{
    const QFileInfo legacyInfo(legacyFilePath);
    const QFileInfo settingsInfo(settingsFilePath);
    if (legacyFilePath.isEmpty() || settingsFilePath.isEmpty() ||
        !legacyInfo.isAbsolute() || !settingsInfo.isAbsolute() ||
        (!legacyInfo.canonicalFilePath().isEmpty() &&
         legacyInfo.canonicalFilePath() == settingsInfo.canonicalFilePath())) {
        fail("Migration requires distinct absolute file paths.");
    }

    QFile legacyFile(legacyFilePath);
    if (!legacyFile.open(QIODevice::ReadOnly)) {
        fail("Could not open the legacy feature data file.");
    }
    if (legacyFile.size() <= 0 || legacyFile.size() > kMaximumLegacyFileBytes) {
        fail("Legacy feature data has an invalid size.");
    }

    const QJsonObject envelope = parseObject(
        legacyFile.readAll(), "Legacy feature data");
    const QJsonValue schemaVersion = envelope.value("schemaVersion");
    const QJsonValue payloadValue = envelope.value("payload");
    const QJsonValue checksumValue = envelope.value("checksum");
    if (!schemaVersion.isDouble() || schemaVersion.toInt(-1) != 1 ||
        !payloadValue.isString() || !checksumValue.isString()) {
        fail("Legacy feature data schema is not supported.");
    }

    const QByteArray payload = payloadValue.toString().toUtf8();
    const QByteArray checksum = QCryptographicHash::hash(
        payload, QCryptographicHash::Sha256).toHex();
    if (checksum != checksumValue.toString().toLatin1()) {
        fail("Legacy feature data integrity check failed.");
    }

    const QJsonObject state = parseObject(payload, "Legacy feature data payload");
    if (!state.value("schemaVersion").isDouble() ||
        state.value("schemaVersion").toInt(-1) != 1 ||
        !state.value("settings").isObject()) {
        fail("Legacy feature data payload schema is not supported.");
    }

    const QJsonObject settingRows = state.value("settings").toObject();
    const QJsonValue accountConfigValue = settingRows.value("application.config");
    if (!accountConfigValue.isObject()) {
        return {};
    }
    const QJsonObject accountConfigRow = accountConfigValue.toObject();
    if (!accountConfigRow.value("value").isObject()) {
        fail("Legacy account configuration is invalid.");
    }

    const QString settingsPath = settingsInfo.absoluteFilePath();
    const SettingsStore store(settingsPath);
    const AppSettings current = store.load();
    AppSettings imported = current;
    LegacySettingsImportResult result;
    applySupportedValues(
        accountConfigRow.value("value").toObject(),
        imported,
        result.importedFields);
    store.validate(imported);
    result.wouldChange = !settingsEqual(current, imported);
    if (dryRun || !result.wouldChange) {
        return result;
    }

    if (QFileInfo::exists(settingsPath)) {
        result.backupPath = makeBackupPath(settingsPath);
        if (!QFile::copy(settingsPath, result.backupPath)) {
            fail("Could not preserve the current settings before migration.");
        }
        QFile::setPermissions(
            result.backupPath,
            QFile::ReadOwner | QFile::WriteOwner);
    }

    store.save(imported);
    result.applied = true;
    return result;
}

} // namespace jule
