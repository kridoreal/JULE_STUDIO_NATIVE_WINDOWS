#include "settings_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaType>
#include <QSaveFile>
#include <QStringList>

#include <cmath>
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

bool integerInRange(const QVariant &value, int minimum, int maximum)
{
    bool converted = false;
    const double number = value.toDouble(&converted);
    return converted && std::isfinite(number) &&
           std::floor(number) == number &&
           number >= minimum && number <= maximum;
}

void validateTtsSettings(const QVariantMap &settings)
{
    const QStringList allowedKeys = {
        "roundSeconds",
        "wordCount",
        "collectionSeconds",
        "votingSeconds",
        "roundTransitionSeconds",
        "votingEnabled",
        "preferredTheme",
        "rewardRanges"
    };
    if (settings.size() > allowedKeys.size()) {
        fail("TTS settings contain too many fields.");
    }
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!allowedKeys.contains(it.key())) {
            fail("TTS settings contain an unsupported field.");
        }
    }

    const auto validateInteger = [&settings](
        const QString &key, int minimum, int maximum) {
        if (settings.contains(key) &&
            !integerInRange(settings.value(key), minimum, maximum)) {
            fail("TTS duration is outside the supported range.");
        }
    };
    validateInteger("roundSeconds", 10, 3600);
    validateInteger("wordCount", 5, 8);
    validateInteger("collectionSeconds", 5, 300);
    validateInteger("votingSeconds", 5, 300);
    validateInteger("roundTransitionSeconds", 3, 15);

    if (settings.contains("votingEnabled") &&
        settings.value("votingEnabled").metaType().id() != QMetaType::Bool) {
        fail("TTS voting setting must be a boolean.");
    }
    if (settings.contains("preferredTheme")) {
        const QVariant theme = settings.value("preferredTheme");
        if (theme.metaType().id() != QMetaType::QString) {
            fail("TTS preferred theme must be text.");
        }
        validateText(theme.toString(), 128, "TTS preferred theme");
    }
    if (!settings.contains("rewardRanges")) return;

    const QVariant rangesValue = settings.value("rewardRanges");
    if (rangesValue.metaType().id() != QMetaType::QVariantMap) {
        fail("TTS reward ranges must be an object.");
    }
    const QVariantMap ranges = rangesValue.toMap();
    const QStringList difficulties = {"easy", "medium", "hard"};
    if (ranges.size() != difficulties.size()) {
        fail("TTS reward ranges must include easy, medium, and hard.");
    }
    for (const QString &difficulty : difficulties) {
        const QVariantList range = ranges.value(difficulty).toList();
        if (range.size() != 2 ||
            !integerInRange(range.value(0), 1, 1000) ||
            !integerInRange(range.value(1), 1, 1000) ||
            range.at(1).toInt() < range.at(0).toInt()) {
            fail("TTS reward range is invalid.");
        }
    }
}

void validateSingerSettings(const QVariantMap &settings)
{
    const QStringList allowedKeys = {
        "enabled", "eventToggles", "filterBadWords", "badWordsList",
        "minGiftCoins", "maxCommentLength", "likeBatchThreshold",
        "likeCooldownSec"
    };
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!allowedKeys.contains(it.key())) {
            fail("Singer settings contain an unsupported field.");
        }
    }

    const auto validateBoolean = [&settings](const QString &key) {
        if (settings.contains(key) &&
            settings.value(key).metaType().id() != QMetaType::Bool) {
            fail("Singer toggle must be a boolean.");
        }
    };
    validateBoolean("enabled");
    validateBoolean("filterBadWords");
    if (settings.contains("eventToggles")) {
        const QVariant value = settings.value("eventToggles");
        if (value.metaType().id() != QMetaType::QVariantMap) {
            fail("Singer event toggles must be an object.");
        }
        const QVariantMap toggles = value.toMap();
        const QStringList allowedToggles = {
            "chat", "gift", "follow", "subscriber", "share", "like"
        };
        for (auto it = toggles.cbegin(); it != toggles.cend(); ++it) {
            if (!allowedToggles.contains(it.key()) ||
                it.value().metaType().id() != QMetaType::Bool) {
                fail("Singer event toggle is invalid.");
            }
        }
    }

    const auto validateInteger = [&settings](
        const QString &key, int minimum, int maximum) {
        if (settings.contains(key) &&
            !integerInRange(settings.value(key), minimum, maximum)) {
            fail("Singer numeric setting is outside the supported range.");
        }
    };
    validateInteger("minGiftCoins", 0, 1000000000);
    validateInteger("maxCommentLength", 1, 500);
    validateInteger("likeBatchThreshold", 1, 1000000);
    validateInteger("likeCooldownSec", 0, 3600);

    if (!settings.contains("badWordsList")) return;
    const QVariant wordsValue = settings.value("badWordsList");
    if (wordsValue.metaType().id() != QMetaType::QStringList &&
        wordsValue.metaType().id() != QMetaType::QVariantList) {
        fail("Singer bad-word filter must be a list.");
    }
    const QVariantList entries = wordsValue.toList();
    const QStringList stringEntries = wordsValue.toStringList();
    const int count = wordsValue.metaType().id() == QMetaType::QStringList
        ? stringEntries.size()
        : entries.size();
    if (count > 100) {
        fail("Singer bad-word filter contains too many entries.");
    }
    for (int index = 0; index < count; ++index) {
        const QVariant entry = wordsValue.metaType().id() == QMetaType::QStringList
            ? QVariant(stringEntries.at(index))
            : entries.at(index);
        if (entry.metaType().id() != QMetaType::QString) {
            fail("Singer bad-word filter entries must be strings.");
        }
        validateText(entry.toString(), 40, "Singer bad-word filter entry");
        if (entry.toString().trimmed().isEmpty()) {
            fail("Singer bad-word filter entries cannot be empty.");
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
    validateTtsSettings(settings.ttsSettings);
    validateSingerSettings(settings.singerSettings);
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
        "voiceSpeed",
        "ttsSettings",
        "singerSettings"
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
    if (values.contains("ttsSettings")) {
        if (!values.value("ttsSettings").isObject()) {
            fail("TTS settings must be an object.");
        }
        settings.ttsSettings =
            values.value("ttsSettings").toObject().toVariantMap();
    }
    if (values.contains("singerSettings")) {
        if (!values.value("singerSettings").isObject()) {
            fail("Singer settings must be an object.");
        }
        settings.singerSettings =
            values.value("singerSettings").toObject().toVariantMap();
    }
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
    QJsonObject savedValues = values;
    if (!settings.ttsSettings.isEmpty()) {
        savedValues.insert(
            "ttsSettings", QJsonObject::fromVariantMap(settings.ttsSettings));
    }
    if (!settings.singerSettings.isEmpty()) {
        savedValues.insert(
            "singerSettings",
            QJsonObject::fromVariantMap(settings.singerSettings));
    }
    const QJsonObject root = {
        {"schemaVersion", kSchemaVersion},
        {"settings", savedValues}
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
