#include "settings_store.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

class SettingsStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void missingFileReturnsDefaults();
    void saveAndLoadRoundTrip();
    void rejectsUnknownFields();
    void rejectsUnsupportedVoiceSpeed();
    void rejectsMalformedTtsSettings();
};

void SettingsStoreTest::missingFileReturnsDefaults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const jule::SettingsStore store(directory.filePath("settings.json"));
    const jule::AppSettings settings = store.load();
    QCOMPARE(settings.ytTargetGoal, 1000);
    QCOMPARE(settings.geminiModel, QString("gemini-3.5-flash-lite"));
    QCOMPARE(settings.geminiTtsVoice, QString("Kore"));
    QCOMPARE(settings.voiceSpeed, QString("normal"));
    QVERIFY(settings.tiktokUsername.isEmpty());
}

void SettingsStoreTest::saveAndLoadRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const jule::SettingsStore store(directory.filePath("settings.json"));
    jule::AppSettings expected;
    expected.tiktokUsername = "streamer";
    expected.ytChannelLiveId = "https://youtube.example/live";
    expected.ytChannelLiveOwner = "@channel";
    expected.ytTargetGoal = 2500;
    expected.aiChatResponsesEnabled = true;
    expected.geminiModel = "gemini-2.5-flash";
    expected.geminiTtsVoice = "Zephyr";
    expected.voiceSpeed = "fast";
    expected.ttsSettings = {
        {"roundSeconds", 90},
        {"wordCount", 8},
        {"collectionSeconds", 45},
        {"votingSeconds", 60},
        {"roundTransitionSeconds", 8},
        {"votingEnabled", true},
        {"preferredTheme", "makanan indonesia"},
        {"rewardRanges", QVariantMap{
            {"easy", QVariantList{7, 12}},
            {"medium", QVariantList{30, 55}},
            {"hard", QVariantList{80, 120}}
        }}
    };
    expected.singerSettings = {
        {"enabled", false},
        {"eventToggles", QVariantMap{
            {"chat", true},
            {"gift", false}
        }},
        {"filterBadWords", true},
        {"badWordsList", QStringList{"spam", "unsafe"}},
        {"maxCommentLength", 80},
        {"minGiftCoins", 10},
        {"likeBatchThreshold", 60},
        {"likeCooldownSec", 15}
    };

    store.save(expected);
    const jule::AppSettings actual = store.load();

    QFile savedFile(directory.filePath("settings.json"));
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    const QJsonObject savedRoot = QJsonDocument::fromJson(savedFile.readAll()).object();
    QCOMPARE(savedRoot.value("schemaVersion").toInt(), 1);
    const QJsonObject savedValues = savedRoot.value("settings").toObject();
    QVERIFY(!savedValues.contains("geminiApiKey"));
    QVERIFY(!savedValues.contains("deepgramApiKey"));
    QVERIFY(!savedValues.contains("tiktokApiKey"));

    QCOMPARE(actual.tiktokUsername, expected.tiktokUsername);
    QCOMPARE(actual.ytChannelLiveId, expected.ytChannelLiveId);
    QCOMPARE(actual.ytChannelLiveOwner, expected.ytChannelLiveOwner);
    QCOMPARE(actual.ytTargetGoal, expected.ytTargetGoal);
    QCOMPARE(actual.aiChatResponsesEnabled, expected.aiChatResponsesEnabled);
    QCOMPARE(actual.geminiModel, expected.geminiModel);
    QCOMPARE(actual.geminiTtsVoice, expected.geminiTtsVoice);
    QCOMPARE(actual.voiceSpeed, expected.voiceSpeed);
    QCOMPARE(actual.ttsSettings.value("roundSeconds").toInt(), 90);
    QCOMPARE(actual.ttsSettings.value("wordCount").toInt(), 8);
    QCOMPARE(actual.ttsSettings.value("preferredTheme").toString(),
             QString("makanan indonesia"));
    QCOMPARE(actual.ttsSettings.value("rewardRanges").toMap()
                 .value("hard").toList().at(1).toInt(), 120);
    QCOMPARE(actual.singerSettings.value("enabled").toBool(), false);
    QCOMPARE(actual.singerSettings.value("eventToggles").toMap()
                 .value("gift").toBool(), false);
    QCOMPARE(actual.singerSettings.value("badWordsList").toStringList(),
             QStringList({"spam", "unsafe"}));
}

void SettingsStoreTest::rejectsUnknownFields()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString path = directory.filePath("settings.json");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QJsonObject settings = {
        {"unexpectedField", true}
    };
    const QJsonObject root = {
        {"schemaVersion", 1},
        {"settings", settings}
    };
    const QByteArray contents = QJsonDocument(root).toJson();
    QCOMPARE(file.write(contents), qint64(contents.size()));
    file.close();

    const jule::SettingsStore store(path);
    QVERIFY_EXCEPTION_THROWN(store.load(), std::runtime_error);
}

void SettingsStoreTest::rejectsUnsupportedVoiceSpeed()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    jule::AppSettings settings;
    settings.voiceSpeed = "very-fast";
    const jule::SettingsStore store(directory.filePath("settings.json"));
    QVERIFY_EXCEPTION_THROWN(store.save(settings), std::runtime_error);
}

void SettingsStoreTest::rejectsMalformedTtsSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    jule::AppSettings settings;
    settings.ttsSettings = {{"wordCount", 9}};
    const jule::SettingsStore store(directory.filePath("settings.json"));
    QVERIFY_EXCEPTION_THROWN(store.save(settings), std::runtime_error);
}

QTEST_GUILESS_MAIN(SettingsStoreTest)

#include "settings_store_test.moc"
