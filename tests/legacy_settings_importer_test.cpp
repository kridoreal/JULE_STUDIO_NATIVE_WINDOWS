#include "legacy_settings_importer.h"
#include "settings_store.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

class LegacySettingsImporterTest final : public QObject
{
    Q_OBJECT

private:
    static void writeLegacyFile(
        const QString &path,
        const QJsonObject &accountConfig);

private slots:
    void importsOnlySupportedNonSecretSettingsAndBacksUp();
    void dryRunDoesNotWriteOrCreateBackup();
    void repeatedImportIsIdempotent();
    void ignoresUnsetLegacyFields();
    void rejectsTamperedLegacyFileWithoutChangingSettings();
};

void LegacySettingsImporterTest::writeLegacyFile(
    const QString &path,
    const QJsonObject &accountConfig)
{
    const QJsonObject state = {
        {"schemaVersion", 1},
        {"settings", QJsonObject{
            {"application.config", QJsonObject{
                {"value", accountConfig},
                {"updatedAt", "2026-01-01T00:00:00.000Z"}
            }}
        }}
    };
    const QByteArray payload =
        QJsonDocument(state).toJson(QJsonDocument::Compact);
    const QByteArray checksum =
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
    const QJsonObject envelope = {
        {"schemaVersion", 1},
        {"payload", QString::fromUtf8(payload)},
        {"checksum", QString::fromLatin1(checksum)}
    };

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        throw std::runtime_error("Could not create legacy test fixture.");
    }
    const QByteArray contents =
        QJsonDocument(envelope).toJson(QJsonDocument::Compact);
    if (file.write(contents) != contents.size()) {
        throw std::runtime_error("Could not write legacy test fixture.");
    }
}

void LegacySettingsImporterTest::importsOnlySupportedNonSecretSettingsAndBacksUp()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString settingsPath = directory.filePath("settings.json");
    jule::SettingsStore store(settingsPath);
    jule::AppSettings original;
    original.tiktokUsername = "old-streamer";
    original.ytTargetGoal = 500;
    store.save(original);
    QFile originalFile(settingsPath);
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    const QByteArray originalContents = originalFile.readAll();
    originalFile.close();

    const QString legacyPath = directory.filePath("jule-feature-data.json");
    writeLegacyFile(legacyPath, {
        {"TIKTOK_USERNAME", "new-streamer"},
        {"YT_CHANNEL_LIVE_ID", "live-id"},
        {"YT_CHANNEL_LIVE_OWNER", "@channel"},
        {"YT_TARGET_GOAL", "2500"},
        {"AI_CHAT_RESPONSES_ENABLED", "true"},
        {"GEMINI_MODEL", "gemini-2.5-flash"},
        {"GEMINI_TTS_VOICE", "Zephyr"},
        {"VOICE_SPEED", "fast"},
        {"GEMINI_API_KEY", "must-not-be-imported"},
        {"TIKTOK_API_KEY", "must-not-be-imported"},
        {"GEMINI_TTS_MODEL", "unsupported-model"}
    });

    const auto result =
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath);
    QVERIFY(result.applied);
    QVERIFY(result.wouldChange);
    QCOMPARE(result.importedFields, 8);
    QVERIFY(!result.backupPath.isEmpty());
    QVERIFY(QFileInfo::exists(result.backupPath));

    const jule::AppSettings imported = store.load();
    QCOMPARE(imported.tiktokUsername, QString("new-streamer"));
    QCOMPARE(imported.ytChannelLiveId, QString("live-id"));
    QCOMPARE(imported.ytChannelLiveOwner, QString("@channel"));
    QCOMPARE(imported.ytTargetGoal, 2500);
    QVERIFY(imported.aiChatResponsesEnabled);
    QCOMPARE(imported.geminiModel, QString("gemini-2.5-flash"));
    QCOMPARE(imported.geminiTtsVoice, QString("Zephyr"));
    QCOMPARE(imported.voiceSpeed, QString("fast"));

    QFile savedFile(settingsPath);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    const QByteArray saved = savedFile.readAll();
    QVERIFY(!saved.contains("must-not-be-imported"));
    QVERIFY(!saved.contains("GEMINI_API_KEY"));

    QFile backup(result.backupPath);
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), originalContents);
}

void LegacySettingsImporterTest::dryRunDoesNotWriteOrCreateBackup()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString legacyPath = directory.filePath("jule-feature-data.json");
    const QString settingsPath = directory.filePath("settings.json");
    writeLegacyFile(legacyPath, {{"TIKTOK_USERNAME", "streamer"}});

    const auto result =
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath, true);
    QVERIFY(result.wouldChange);
    QVERIFY(!result.applied);
    QVERIFY(result.backupPath.isEmpty());
    QVERIFY(!QFileInfo::exists(settingsPath));
}

void LegacySettingsImporterTest::repeatedImportIsIdempotent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString legacyPath = directory.filePath("jule-feature-data.json");
    const QString settingsPath = directory.filePath("settings.json");
    writeLegacyFile(legacyPath, {{"TIKTOK_USERNAME", "streamer"}});

    const auto first =
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath);
    QVERIFY(first.applied);
    const auto second =
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath);
    QVERIFY(!second.applied);
    QVERIFY(!second.wouldChange);
    QVERIFY(second.backupPath.isEmpty());
}

void LegacySettingsImporterTest::ignoresUnsetLegacyFields()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString legacyPath = directory.filePath("jule-feature-data.json");
    const QString settingsPath = directory.filePath("settings.json");
    jule::SettingsStore store(settingsPath);
    jule::AppSettings original;
    original.tiktokUsername = "keep-this";
    original.ytTargetGoal = 2500;
    store.save(original);
    writeLegacyFile(legacyPath, {
        {"TIKTOK_USERNAME", ""},
        {"YT_TARGET_GOAL", ""},
        {"AI_CHAT_RESPONSES_ENABLED", ""},
        {"GEMINI_MODEL", ""}
    });

    const auto result =
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath);
    QCOMPARE(result.importedFields, 0);
    QVERIFY(!result.wouldChange);
    QVERIFY(!result.applied);
    QVERIFY(result.backupPath.isEmpty());
    QCOMPARE(store.load().tiktokUsername, QString("keep-this"));
    QCOMPARE(store.load().ytTargetGoal, 2500);
}

void LegacySettingsImporterTest::rejectsTamperedLegacyFileWithoutChangingSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString legacyPath = directory.filePath("jule-feature-data.json");
    const QString settingsPath = directory.filePath("settings.json");
    writeLegacyFile(legacyPath, {{"TIKTOK_USERNAME", "streamer"}});

    QFile legacyFile(legacyPath);
    QVERIFY(legacyFile.open(QIODevice::ReadWrite));
    QByteArray contents = legacyFile.readAll();
    contents.replace("streamer", "tampered");
    QVERIFY(legacyFile.resize(0));
    QVERIFY(legacyFile.seek(0));
    QCOMPARE(legacyFile.write(contents), qint64(contents.size()));
    legacyFile.close();

    const jule::SettingsStore store(settingsPath);
    QVERIFY_THROWS_EXCEPTION(
        std::runtime_error,
        jule::LegacySettingsImporter::importFile(legacyPath, settingsPath));
    QVERIFY(!QFileInfo::exists(settingsPath));
    QVERIFY(store.load().tiktokUsername.isEmpty());
}

QTEST_GUILESS_MAIN(LegacySettingsImporterTest)

#include "legacy_settings_importer_test.moc"
