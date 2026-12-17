#include "games/labirin/labirin_game_engine.h"

#include <QMetaObject>
#include <QSignalSpy>
#include <QtTest>

class LabirinGameEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void lobbyCancelsWhenNoPlayersJoin();
    void lobbyAndCountdownTransitionIntoRace();
    void completingMazePublishesWinnerAndResult();
};

void LabirinGameEngineTest::lobbyCancelsWhenNoPlayersJoin()
{
    qint64 now = 1000;
    jule::labirin::LabirinGameEngine engine([&now] { return now; });
    QSignalSpy events(&engine, &jule::labirin::LabirinGameEngine::eventOccurred);
    QVERIFY(events.isValid());
    QVERIFY(engine.start("Tester", 15).success);
    QVERIFY(engine.status() == jule::labirin::GameStatus::Lobby);
    for (int tick = 0; tick < 60; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onSecondTick", Qt::DirectConnection));
    }

    QVERIFY(engine.status() == jule::labirin::GameStatus::Idle);
    QVERIFY(!engine.currentMaze().has_value());
    QVERIFY(events.count() >= 61);
    const QList<QVariant> finalEvent = events.takeLast();
    QCOMPARE(finalEvent.at(0).toString(), QString("LABIRIN_GAME_ENDED"));
    QCOMPARE(finalEvent.at(1).toMap().value("reason").toString(), QString("no_players"));
}

void LabirinGameEngineTest::lobbyAndCountdownTransitionIntoRace()
{
    qint64 now = 1000;
    jule::labirin::LabirinGameEngine engine([&now] { return now; });
    QVERIFY(engine.start("Tester", 15).success);
    QVERIFY(engine.join("runner").success);

    for (int tick = 0; tick < 60; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onSecondTick", Qt::DirectConnection));
    }
    QVERIFY(engine.status() == jule::labirin::GameStatus::Countdown);
    QCOMPARE(engine.join("late-runner").reason, QString("registration_closed"));

    for (int tick = 0; tick < 3; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onSecondTick", Qt::DirectConnection));
    }
    QVERIFY(engine.status() == jule::labirin::GameStatus::Playing);
    QCOMPARE(engine.publicState().value("status").toString(), QString("playing"));
}

void LabirinGameEngineTest::completingMazePublishesWinnerAndResult()
{
    qint64 now = 5000;
    jule::labirin::LabirinGameEngine engine([&now] { return now; });
    QSignalSpy events(&engine, &jule::labirin::LabirinGameEngine::eventOccurred);
    QVERIFY(events.isValid());
    QSignalSpy rewardBatches(
        &engine, &jule::labirin::LabirinGameEngine::pointRewardsBatch);
    QVERIFY(rewardBatches.isValid());

    QVERIFY(engine.start("Tester", 15).success);
    QVERIFY(engine.join("maze-winner", {}, "tiktok", "tt-123").success);
    for (int tick = 0; tick < 63; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onSecondTick", Qt::DirectConnection));
    }
    QVERIFY(engine.status() == jule::labirin::GameStatus::Playing);

    const auto &maze = engine.currentMaze();
    QVERIFY(maze.has_value());
    const auto path = jule::labirin::MazeGenerator::solveBfs(
        maze->grid, maze->start, maze->exit);
    QVERIFY(path.has_value());
    now += 1140;
    for (std::size_t index = 1; index < path->size(); ++index) {
        const auto previous = (*path)[index - 1];
        const auto next = (*path)[index];
        const QString direction = next.x > previous.x ? "right"
            : next.x < previous.x ? "left"
            : next.y > previous.y ? "down" : "up";
        const auto result = engine.movePlayer("maze-winner", direction);
        QVERIFY(result.success);
    }

    QVERIFY(engine.status() == jule::labirin::GameStatus::Finished);
    QCOMPARE(engine.publicState().value("finishersCount").toInt(), 1);
    QCOMPARE(engine.publicState().value("leaderboard").toList().size(), 1);

    bool sawWinner = false;
    bool sawResult = false;
    bool sawJoinReward = false;
    for (const QList<QVariant> &event : events) {
        const QString name = event.at(0).toString();
        const QVariantMap payload = event.at(1).toMap();
        sawWinner = sawWinner || name == "LABIRIN_WINNER_DECLARED";
        if (name == "LABIRIN_POINT_REWARD") {
            const QVariantMap identity = payload.value("identity").toMap();
            QCOMPARE(identity.value("platform").toString(), QString("tiktok"));
            QCOMPARE(identity.value("platformUserId").toString(), QString("tt-123"));
            sawJoinReward = sawJoinReward ||
                payload.value("idempotencyKey").toString().startsWith("labirin_join_");
        }
        if (name == "LABIRIN_GAME_RESULT_READY") {
            sawResult = true;
            QCOMPARE(payload.value("totalPlayers").toInt(), 1);
            QCOMPARE(payload.value("finishersCount").toInt(), 1);
        }
    }
    QVERIFY(sawWinner);
    QVERIFY(sawResult);
    QVERIFY(sawJoinReward);
    QCOMPARE(rewardBatches.size(), 1);
    const QVariantList finishBatch =
        rewardBatches.first().first().toList();
    QCOMPARE(finishBatch.size(), 1);
    const QVariantMap finishReward = finishBatch.first().toMap();
    QCOMPARE(finishReward.value("points").toInt(), 1000);
    QCOMPARE(finishReward.value("idempotencyKey").toString()
                 .contains("_win_"), true);
}

QTEST_GUILESS_MAIN(LabirinGameEngineTest)

#include "labirin_game_engine_test.moc"
