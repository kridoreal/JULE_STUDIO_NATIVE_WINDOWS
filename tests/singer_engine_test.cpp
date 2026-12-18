#include "games/singer/singer_engine.h"

#include <QtTest>

class SingerEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void prioritizesQueueAndBoundsSize();
    void waitsForPlaybackCompletionBeforeAdvancing();
    void resumesQueuedSpeechAfterCompletionWhilePaused();
    void skipsCurrentSpeechWithoutClearingQueue();
    void filtersAndDeduplicatesLiveChat();
    void appliesEventTogglesAndBadWordSettings();
    void deduplicatesCommentsPerPlatformIdentity();
    void boundsQueuedLiveChatToRecentMessages();
    void routesPlatformSpecificLiveAnnouncements();
    void batchesLiveLikes();
};

void SingerEngineTest::prioritizesQueueAndBoundsSize()
{
    jule::games::SingerEngine engine;
    QVERIFY(engine.enqueue("chat", "viewer", "Hello", 3).success);
    QVERIFY(engine.enqueue("gift", "gifter", "Gift", 1).success);
    const QVariantMap state = engine.publicState();
    QCOMPARE(state.value("queueSize").toInt(), 1);
    QVERIFY(!state.value("queue").toList().isEmpty());
    QVERIFY(engine.clear().success);
    QCOMPARE(engine.publicState().value("queueSize").toInt(), 0);
}

void SingerEngineTest::waitsForPlaybackCompletionBeforeAdvancing()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    QVERIFY(engine.enqueue("chat", "first", "First", 3).success);
    QVERIFY(engine.enqueue("gift", "second", "Second", 1).success);
    QCOMPARE(speechRequests.size(), 1);
    QCOMPARE(speechRequests.at(0).at(0).toString(), QString("First"));
    QCOMPARE(engine.publicState().value("current").toMap().value("text").toString(),
             QString("First"));

    engine.completeCurrent();
    QVERIFY(engine.publicState().value("current").isNull());
    QTRY_COMPARE_WITH_TIMEOUT(speechRequests.size(), 2, 1500);
    QCOMPARE(speechRequests.at(1).at(0).toString(), QString("Second"));
}

void SingerEngineTest::resumesQueuedSpeechAfterCompletionWhilePaused()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    QVERIFY(engine.enqueue("chat", "first", "First", 3).success);
    QVERIFY(engine.enqueue("chat", "second", "Second", 3).success);
    QVERIFY(engine.pause().success);
    engine.completeCurrent();
    QCOMPARE(speechRequests.size(), 1);

    QVERIFY(engine.resume().success);
    QCOMPARE(speechRequests.size(), 2);
    QCOMPARE(speechRequests.at(1).at(0).toString(), QString("Second"));
}

void SingerEngineTest::skipsCurrentSpeechWithoutClearingQueue()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(engine.enqueue("chat", "first", "First", 3).success);
    QVERIFY(engine.enqueue("chat", "second", "Second", 3).success);

    QVERIFY(engine.skipCurrent().success);
    QCOMPARE(speechRequests.size(), 2);
    QCOMPARE(speechRequests.at(1).at(0).toString(), QString("Second"));
    QCOMPARE(engine.publicState().value("queueSize").toInt(), 0);
}

void SingerEngineTest::filtersAndDeduplicatesLiveChat()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    engine.handleLiveEvent("chat", {
        {"platform", "tiktok"},
        {"eventId", "unsafe-1"},
        {"platformUserId", "viewer-1"},
        {"authorName", "Viewer"},
        {"message", "anjing"}
    });
    QCOMPARE(speechRequests.size(), 0);

    const QVariantMap safeChat{
        {"platform", "tiktok"},
        {"eventId", "safe-1"},
        {"platformUserId", "viewer-1"},
        {"authorName", "Viewer"},
        {"message", "Halo semua"}
    };
    engine.handleLiveEvent("chat", safeChat);
    QVariantMap duplicate = safeChat;
    duplicate.insert("eventId", "safe-2");
    engine.handleLiveEvent("chat", duplicate);

    QCOMPARE(speechRequests.size(), 1);
    QCOMPARE(speechRequests.at(0).at(0).toString(),
             QString("Viewer berkomentar: Halo semua"));
}

void SingerEngineTest::appliesEventTogglesAndBadWordSettings()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    const auto configured = engine.configureSettings({
        {"eventToggles", QVariantMap{{"chat", false}}},
        {"filterBadWords", true},
        {"badWordsList", QStringList{"spoiler"}}
    });
    QVERIFY(configured.success);
    engine.handleLiveEvent("chat", {
        {"platform", "tiktok"},
        {"eventId", "toggle-off"},
        {"platformUserId", "viewer"},
        {"authorName", "Viewer"},
        {"message", "Halo"}
    });
    QCOMPARE(speechRequests.size(), 0);

    QVERIFY(engine.configureSettings({
        {"eventToggles", QVariantMap{{"chat", true}}}
    }).success);
    engine.handleLiveEvent("chat", {
        {"platform", "tiktok"},
        {"eventId", "filtered"},
        {"platformUserId", "viewer"},
        {"authorName", "Viewer"},
        {"message", "Ini spoiler"}
    });
    QCOMPARE(speechRequests.size(), 0);

    QVERIFY(engine.configureSettings({{"filterBadWords", false}}).success);
    engine.handleLiveEvent("chat", {
        {"platform", "tiktok"},
        {"eventId", "filter-disabled"},
        {"platformUserId", "viewer"},
        {"authorName", "Viewer"},
        {"message", "Ini spoiler"}
    });
    QCOMPARE(speechRequests.size(), 1);
}

void SingerEngineTest::deduplicatesCommentsPerPlatformIdentity()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);

    const QVariantMap tiktokChat{
        {"platform", "tiktok"},
        {"eventId", "tiktok-event"},
        {"platformUserId", "same-user-id"},
        {"authorName", "Viewer"},
        {"message", "Halo"}
    };
    engine.handleLiveEvent("chat", tiktokChat);
    QVariantMap youtubeChat = tiktokChat;
    youtubeChat.insert("platform", "youtube");
    youtubeChat.insert("eventId", "youtube-event");
    engine.handleLiveEvent("chat", youtubeChat);

    QCOMPARE(speechRequests.size(), 1);
    QCOMPARE(engine.publicState().value("queueSize").toInt(), 1);
    QCOMPARE(engine.publicState().value("queue").toList().first().toMap()
                 .value("text").toString(),
             QString("Viewer berkomentar: Halo"));
}

void SingerEngineTest::boundsQueuedLiveChatToRecentMessages()
{
    jule::games::SingerEngine engine;
    for (int index = 0; index < 5; ++index) {
        engine.handleLiveEvent("chat", {
            {"platform", "tiktok"},
            {"eventId", QString("chat-%1").arg(index)},
            {"platformUserId", QString("user-%1").arg(index)},
            {"authorName", QString("User %1").arg(index)},
            {"message", QString("Pesan %1").arg(index)}
        });
    }

    const QVariantMap state = engine.publicState();
    const QVariantList queue = state.value("queue").toList();
    QCOMPARE(queue.size(), 3);
    QCOMPARE(state.value("current").toMap().value("text").toString(),
             QString("User 0 berkomentar: Pesan 0"));
    QCOMPARE(queue.at(0).toMap().value("text").toString(),
             QString("User 2 berkomentar: Pesan 2"));
    QCOMPARE(queue.at(2).toMap().value("text").toString(),
             QString("User 4 berkomentar: Pesan 4"));
}

void SingerEngineTest::routesPlatformSpecificLiveAnnouncements()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    engine.handleLiveEvent("follow", {
        {"platform", "youtube"},
        {"eventId", "yt-follow"},
        {"authorName", "Viewer"}
    });
    QCOMPARE(speechRequests.size(), 0);

    engine.handleLiveEvent("follow", {
        {"platform", "tiktok"},
        {"eventId", "tt-follow"},
        {"authorName", "Rani"}
    });
    QCOMPARE(speechRequests.at(0).at(0).toString(),
             QString("Terima kasih kepada Rani yang sudah mengikuti!"));

    engine.handleLiveEvent("member", {
        {"platform", "youtube"},
        {"eventId", "yt-member"},
        {"authorName", "Bima"},
        {"tier", "Membership baru"}
    });
    const QVariantList queued =
        engine.publicState().value("queue").toList();
    QCOMPARE(queued.size(), 1);
    QCOMPARE(queued.first().toMap().value("text").toString(),
             QString("Selamat datang, Bima, sebagai subscriber baru YouTube (Membership baru)!"));
}

void SingerEngineTest::batchesLiveLikes()
{
    jule::games::SingerEngine engine;
    QSignalSpy speechRequests(
        &engine, &jule::games::SingerEngine::speechRequested);
    QVERIFY(speechRequests.isValid());

    engine.handleLiveEvent("like", {
        {"platform", "tiktok"},
        {"eventId", "like-batch-1"},
        {"count", 50}
    });
    QCOMPARE(speechRequests.size(), 1);
    QCOMPARE(speechRequests.at(0).at(0).toString(),
             QString("Terima kasih atas 50 like dukungannya!"));
}

QTEST_GUILESS_MAIN(SingerEngineTest)

#include "singer_engine_test.moc"
