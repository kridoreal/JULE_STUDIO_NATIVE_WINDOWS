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

QTEST_GUILESS_MAIN(SingerEngineTest)

#include "singer_engine_test.moc"
