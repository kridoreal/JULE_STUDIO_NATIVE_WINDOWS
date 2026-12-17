#include "games/siapa/siapa_engine.h"
#include "games/siapa/siapa_history_store.h"

#include <QMetaObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class SiapaEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void opensLobbyAndRejectsDuplicatePlayers();
    void cancelsLobbyWithoutEnoughPlayers();
    void runsFinalRoundAndStopsCleanly();
};

void SiapaEngineTest::opensLobbyAndRejectsDuplicatePlayers()
{
    jule::games::SiapaEngine engine;
    const auto started = engine.startLobby("Streamer", 2);
    QVERIFY(started.success);
    QCOMPARE(engine.status(), QString("lobby"));
    QCOMPARE(engine.publicState().value("countdown").toInt(), 10);

    QVERIFY(engine.join("@ViewerOne").success);
    QVERIFY(!engine.join("viewerone").success);
    QVERIFY(engine.join("ViewerTwo").success);
    QCOMPARE(engine.publicState().value("players").toInt(), 2);

    QVERIFY(engine.stop("Streamer").success);
    QCOMPARE(engine.status(), QString("idle"));
}

void SiapaEngineTest::cancelsLobbyWithoutEnoughPlayers()
{
    jule::games::SiapaEngine engine;
    QVERIFY(engine.startLobby("Streamer", 10).success);
    QVERIFY(engine.join("SoloViewer").success);
    for (int tick = 0; tick < 10; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(engine.status(), QString("idle"));
    QCOMPARE(engine.publicState().value("players").toInt(), 0);
}

void SiapaEngineTest::runsFinalRoundAndStopsCleanly()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::SiapaHistoryStore historyStore(
        directory.filePath("siapa-history.json"));
    jule::games::SiapaEngine engine;
    QSignalSpy rewards(&engine, &jule::games::SiapaEngine::pointReward);
    QVERIFY(rewards.isValid());
    QSignalSpy rewardBatches(
        &engine, &jule::games::SiapaEngine::pointRewardsBatch);
    QVERIFY(rewardBatches.isValid());
    engine.setHistoryStore(&historyStore);
    QVERIFY(engine.startLobby("Streamer", 10).success);
    QVERIFY(engine.join("Alice", "tiktok", "tt-alice").success);
    QVERIFY(engine.join("Bob", "youtube", "yt-bob").success);
    QCOMPARE(rewards.size(), 2);
    for (const QList<QVariant> &arguments : rewards) {
        const QVariantMap reward = arguments.first().toMap();
        QCOMPARE(reward.value("points").toInt(), 5);
        QVERIFY(reward.value("idempotencyKey").toString()
                    .startsWith("siapa_join_"));
    }

    for (int tick = 0; tick < 10; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(engine.status(), QString("preparing"));
    for (int tick = 0; tick < 30; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(engine.status(), QString("running"));
    const QVariantMap challenge =
        engine.publicState().value("currentChallenge").toMap();
    QCOMPARE(challenge.value("id").toString(), QString("FINAL_DUEL"));
    QCOMPARE(challenge.value("choices").toList().size(), 4);

    QVERIFY(!engine.handlePlayerInput("Alice", "!pilih 5"));
    QVERIFY(engine.handlePlayerInput("Alice", "!pilih 1"));
    QVERIFY(engine.handlePlayerInput("Bob", "!pilih 1"));
    for (int tick = 0; tick < 30; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(engine.status(), QString("eliminating"));
    for (int tick = 0; tick < 4; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(engine.status(), QString("winner"));
    QVERIFY(!engine.publicState().value("winner").toMap().value("username").toString().isEmpty());
    QCOMPARE(historyStore.leaderboard().size(), 2);
    QCOMPARE(engine.publicState().value("leaderboard").toList().size(), 2);

    QVERIFY(engine.stop().success);
    QCOMPARE(engine.status(), QString("idle"));
    QCOMPARE(rewardBatches.size(), 1);
    const QVariantList batch =
        rewardBatches.first().first().toList();
    QCOMPARE(batch.size(), 2);
    bool sawAliceResult = false;
    bool sawBobResult = false;
    for (const QVariant &entry : batch) {
        const QVariantMap reward = entry.toMap();
        const QVariantMap identity = reward.value("identity").toMap();
        QVERIFY(reward.value("points").toInt() > 0);
        const QString key = reward.value("idempotencyKey").toString();
        QVERIFY(key.startsWith("siapa_result_"));
        sawAliceResult = sawAliceResult ||
            identity.value("platformUserId").toString() == "tt-alice";
        sawBobResult = sawBobResult ||
            identity.value("platformUserId").toString() == "yt-bob";
    }
    QVERIFY(sawAliceResult);
    QVERIFY(sawBobResult);
}

QTEST_GUILESS_MAIN(SiapaEngineTest)

#include "siapa_engine_test.moc"
