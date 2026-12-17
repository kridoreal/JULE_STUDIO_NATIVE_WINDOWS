#include "games/mediashare/media_share_engine.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

class MediaShareEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void submitNormalizesSupportedMediaAndPersists();
    void normalizesTikTokAndSpotifyEmbeds();
    void rejectsUntrustedUrlsAndInvalidDuration();
    void controlsQueueAndKeepsBoundedHistory();
    void malformedStoreIsPreservedAndBlocksWrites();
};

void MediaShareEngineTest::submitNormalizesSupportedMediaAndPersists()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("media-share.json");
    {
        jule::games::MediaShareEngine engine(filePath);
        const auto result = engine.submit(
            "https://youtu.be/dQw4w9WgXcQ?t=20",
            "Viewer One",
            "<b>Please</b>\n play this",
            15);
        QVERIFY2(result.success, qPrintable(result.message));
        QCOMPARE(result.item.value("platform").toString(), QString("youtube"));
        QCOMPARE(result.item.value("mediaUrl").toString(),
                 QString("https://www.youtube.com/watch?v=dQw4w9WgXcQ"));
        QCOMPARE(result.item.value("message").toString(),
                 QString("bPlease/b play this"));
        QCOMPARE(engine.publicState().value("queue").toList().size(), 1);
    }

    jule::games::MediaShareEngine restored(filePath);
    const QVariantList queue = restored.publicState().value("queue").toList();
    QCOMPARE(queue.size(), 1);
    QCOMPARE(queue.first().toMap().value("username").toString(), QString("Viewer One"));
}

void MediaShareEngineTest::rejectsUntrustedUrlsAndInvalidDuration()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::MediaShareEngine engine(directory.filePath("media-share.json"));

    QVERIFY(!engine.submit(
        "http://www.youtube.com/watch?v=dQw4w9WgXcQ", "viewer", {}, 15).success);
    QVERIFY(!engine.submit(
        "https://127.0.0.1/admin", "viewer", {}, 15).success);
    QVERIFY(!engine.submit(
        "https://youtube.com.evil.example/watch?v=dQw4w9WgXcQ",
        "viewer", {}, 15).success);
    QVERIFY(!engine.submit(
        "https://user:password@youtube.com/watch?v=dQw4w9WgXcQ",
        "viewer", {}, 15).success);
    QVERIFY(!engine.submit(
        "https://www.youtube.com/watch?v=not-a-video",
        "viewer", {}, 15).success);
    QVERIFY(!engine.submit(
        "https://open.spotify.com/track/0123456789012345678901",
        "viewer", {}, 4).success);
    QVERIFY(engine.publicState().value("queue").toList().isEmpty());
}

void MediaShareEngineTest::normalizesTikTokAndSpotifyEmbeds()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::MediaShareEngine engine(directory.filePath("media-share.json"));
    const auto tiktok = engine.submit(
        "https://www.tiktok.com/@creator/video/1234567890123456789",
        "viewer-one",
        {},
        15);
    QVERIFY(tiktok.success);
    QCOMPARE(tiktok.item.value("playbackType").toString(),
             QString("tiktok_embed"));
    QCOMPARE(tiktok.item.value("videoId").toString(),
             QString("1234567890123456789"));

    const auto spotify = engine.submit(
        "https://open.spotify.com/intl-id/track/0123456789012345678901",
        "viewer-two",
        {},
        15);
    QVERIFY(spotify.success);
    QCOMPARE(spotify.item.value("playbackType").toString(),
             QString("spotify_embed"));
    QCOMPARE(spotify.item.value("mediaMode").toString(), QString("audio"));
    QCOMPARE(engine.publicState().value("queue").toList().size(), 2);
}

void MediaShareEngineTest::controlsQueueAndKeepsBoundedHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::MediaShareEngine engine(directory.filePath("media-share.json"));
    QVERIFY(engine.submit(
        "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "first", {}, 15).success);
    QVERIFY(engine.submit(
        "https://open.spotify.com/track/0123456789012345678901",
        "second", {}, 15).success);

    QVERIFY(engine.control("next").value("success").toBool());
    QCOMPARE(engine.publicState().value("playbackStatus").toString(),
             QString("playing"));
    QVERIFY(engine.control("pause").value("success").toBool());
    QVERIFY(engine.control("resume").value("success").toBool());
    QVERIFY(engine.control("skip").value("success").toBool());
    QCOMPARE(engine.publicState().value("history").toList().size(), 1);
    QVERIFY(engine.control("next").value("success").toBool());
    QVERIFY(engine.control("stop").value("success").toBool());
    QCOMPARE(engine.publicState().value("history").toList().size(), 2);
    QCOMPARE(engine.publicState().value("playbackStatus").toString(),
             QString("idle"));
}

void MediaShareEngineTest::malformedStoreIsPreservedAndBlocksWrites()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("media-share.json");
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray corrupted = R"({"version":99,"queue":[]})";
    QCOMPARE(file.write(corrupted), qint64(corrupted.size()));
    file.close();

    jule::games::MediaShareEngine engine(filePath);
    QVERIFY(!engine.publicState().value("storageError").toString().isEmpty());
    QVERIFY(!engine.submit(
        "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "viewer", {}, 15).success);

    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), corrupted);
}

QTEST_GUILESS_MAIN(MediaShareEngineTest)

#include "media_share_engine_test.moc"
