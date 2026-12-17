#include "settings_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStringList>

#include <stdexcept>
#include <utility>

namespace jule {
namespace {

constexpr int kSchemaVersion = 1;
constexpr qint64 kMaximumSettingsBytes = 64 * 1024;
constexpr int kMaximumTargetGoal = 1000000000;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

void validateText(const QString &value, int maximumLength, const char *field)
{
    if (value.size() > maximumLength) {
        fail(QString::fromLatin1(field) + " is too long.");
    }

    for (const QChar character : value) {
        if (character.isNull() || character.category() == QChar::Other_Control) {
            fail(QString::fromLatin1(field) + " contains a control character.");
        }
    }
}

void validateSettings(const AppSettings &settings)
{
    validateText(settings.tiktokUsername, 128, "TikTok username");
    validateText(settings.ytChannelLiveId, 2048, "YouTube live source");
    validateText(settings.ytChannelLiveOwner, 256, "YouTube channel owner");
    validateText(settings.geminiModel, 128, "Gemini model");
    validateText(settings.geminiTtsVoice, 80, "Gemini TTS voice");

    if (settings.ytTargetGoal < 0 || settings.ytTargetGoal > kMaximumTargetGoal) {
        fail("YouTube target goal is outside the supported range.");
    }

    const QStringList supportedModels = {
        "gemini-3.5-flash-lite",
        "gemini-2.5-flash",
        "gemini-2.5-pro"
    };
    if (!supportedModels.contains(settings.geminiModel)) {
        fail("Gemini model is not supported.");
    }

    const QStringList supportedVoices = {
        "Zephyr", "Puck", "Charon", "Kore", "Fenrir", "Leda", "Orus", "Aoede",
        "Callirrhoe", "Autonoe", "Enceladus", "Iapetus", "Umbriel", "Algieba",
        "Despina", "Erinome", "Algenib", "Rasalgethi", "Laomedeia", "Achernar",
        "Alnilam", "Schedar", "Gacrux", "Pulcherrima", "Achird",
        "Zubenelgenubi", "Vindemiatrix", "Sadachbia", "Sadaltager", "Sulafat"
    };
    if (!supportedVoices.contains(settings.geminiTtsVoice)) {
        fail("Gemini TTS voice is not supported.");
    }

    if (settings.voiceSpeed != "slow" &&
        settings.voiceSpeed != "normal" &&
        settings.voiceSpeed != "fast") {
        fail("Voice speed is not supported.");
    }
}

QString readString(
    const QJsonObject &object,
    const QString &key,
    const QString &defaultValue)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return defaultValue;
    }
    if (!value.isString()) {
        fail(key + " must be a string.");
    }
    return value.toString();
}

int readInteger(const QJsonObject &object, const QString &key, int defaultValue)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return defaultValue;
    }
    if (!value.isDouble()) {
        fail(key + " must be an integer.");
    }

    const double number = value.toDouble();
    if (number < 0 || number > kMaximumTargetGoal ||
        number != static_cast<double>(static_cast<int>(number))) {
        fail(key + " must be a supported integer.");
    }
    return static_cast<int>(number);
}

bool readBoolean(const QJsonObject &object, const QString &key, bool defaultValue)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return defaultValue;
    }
    if (!value.isBool()) {
        fail(key + " must be a boolean.");
    }
    return value.toBool();
}

void rejectUnknownKeys(const QJsonObject &object, const QStringList &allowedKeys)
{
    for (const QString &key : object.keys()) {
        if (!allowedKeys.contains(key)) {
            fail("Settings contain an unsupported field: " + key);
        }
    }
}

} // namespace

SettingsStore::SettingsStore(QString filePath)
    : filePath_(std::move(filePath))
{
    if (filePath_.isEmpty() || !QFileInfo(filePath_).isAbsolute()) {
        fail("Settings storage requires an absolute file path.");
    }
}

AppSettings SettingsStore::load() const
{
    if (!QFileInfo::exists(filePath_)) {
        return {};
    }

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        fail("Could not open the settings file.");
    }
    if (file.size() <= 0 || file.size() > kMaximumSettingsBytes) {
        fail("Settings file has an invalid size.");
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail("Settings file is not valid JSON.");
    }

    const QJsonObject root = document.object();
    rejectUnknownKeys(root, {"schemaVersion", "settings"});
    if (!root.value("schemaVersion").isDouble() ||
        root.value("schemaVersion").toInt(-1) != kSchemaVersion) {
        fail("Settings schema version is not supported.");
    }
    if (!root.value("settings").isObject()) {
        fail("Settings payload must be an object.");
    }

    const QJsonObject values = root.value("settings").toObject();
    rejectUnknownKeys(values, {
        "tiktokUsername",
        "ytChannelLiveId",
        "ytChannelLiveOwner",
        "ytTargetGoal",
        "aiChatResponsesEnabled",
        "geminiModel",
        "geminiTtsVoice",
        "voiceSpeed"
    });

    AppSettings settings;
    settings.tiktokUsername = readString(values, "tiktokUsername", settings.tiktokUsername);
    settings.ytChannelLiveId = readString(values, "ytChannelLiveId", settings.ytChannelLiveId);
    settings.ytChannelLiveOwner = readString(
        values, "ytChannelLiveOwner", settings.ytChannelLiveOwner);
    settings.ytTargetGoal = readInteger(values, "ytTargetGoal", settings.ytTargetGoal);
    settings.aiChatResponsesEnabled = readBoolean(
        values, "aiChatResponsesEnabled", settings.aiChatResponsesEnabled);
    settings.geminiModel = readString(values, "geminiModel", settings.geminiModel);
    settings.geminiTtsVoice = readString(values, "geminiTtsVoice", settings.geminiTtsVoice);
    settings.voiceSpeed = readString(values, "voiceSpeed", settings.voiceSpeed);
    validateSettings(settings);
    return settings;
}

void SettingsStore::validate(const AppSettings &settings) const
{
    validateSettings(settings);
}

void SettingsStore::save(const AppSettings &settings) const
{
    validate(settings);

    const QString parentDirectory = QFileInfo(filePath_).absolutePath();
    if (!QDir().mkpath(parentDirectory)) {
        fail("Could not create the settings directory.");
    }

    const QJsonObject values = {
        {"tiktokUsername", settings.tiktokUsername},
        {"ytChannelLiveId", settings.ytChannelLiveId},
        {"ytChannelLiveOwner", settings.ytChannelLiveOwner},
        {"ytTargetGoal", settings.ytTargetGoal},
        {"aiChatResponsesEnabled", settings.aiChatResponsesEnabled},
        {"geminiModel", settings.geminiModel},
        {"geminiTtsVoice", settings.geminiTtsVoice},
        {"voiceSpeed", settings.voiceSpeed}
    };
    const QJsonObject root = {
        {"schemaVersion", kSchemaVersion},
        {"settings", values}
    };
    const QByteArray contents = QJsonDocument(root).toJson(QJsonDocument::Indented);

    QSaveFile file(filePath_);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open the settings file for writing.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write the complete settings file.");
    }
    if (!file.commit()) {
        fail("Could not atomically replace the settings file.");
    }
}

} // namespace jule
