#include "games/labirin/player_manager.h"

#include <QtTest>

class LabirinPlayerTest final : public QObject
{
    Q_OBJECT

private slots:
    void rejectsEmptyAndDuplicateNames();
    void movementFinishesAndPublishesLeaderboardFields();
    void movementRejectsWallsAndInvalidDirections();
    void acceptsOnlySafeAvatarUrls();
    void appliesConsecutiveMovesWithoutCooldown();
};

void LabirinPlayerTest::rejectsEmptyAndDuplicateNames()
{
    jule::labirin::PlayerManager players;
    const auto invalid = players.addPlayer("  ", {1, 1}, {}, 1000);
    QVERIFY(!invalid.success);
    QCOMPARE(invalid.reason, QString("invalid_username"));

    const auto invalidPosition = players.addPlayer("viewer", {-1, 1}, {}, 1000);
    QVERIFY(!invalidPosition.success);
    QCOMPARE(invalidPosition.reason, QString("invalid_position"));

    const auto added = players.addPlayer("@Streamer", {1, 1}, {}, 1000);
    QVERIFY(added.success);
    QCOMPARE(added.player->username, QString("Streamer"));

    const auto duplicate = players.addPlayer("streamer", {1, 1}, {}, 2000);
    QVERIFY(!duplicate.success);
    QCOMPARE(duplicate.reason, QString("already_joined"));
    QCOMPARE(duplicate.player->userId, added.player->userId);
    QCOMPARE(players.count(), 1);
}

void LabirinPlayerTest::movementFinishesAndPublishesLeaderboardFields()
{
    jule::labirin::PlayerManager players;
    const jule::labirin::MazeGrid grid = {
        {1, 1, 1, 1},
        {1, 0, 0, 1},
        {1, 0, 0, 1},
        {1, 1, 1, 1}
    };
    QVERIFY(players.addPlayer("winner", {1, 1}, {}, 1000).success);

    const auto result = players.movePlayer(
        "winner", "right", grid, {2, 1}, 1000, 2140);
    QVERIFY(result.success);
    QVERIFY(result.moved);
    QVERIFY(result.finished);
    QCOMPARE(result.rank, 1);
    QVERIFY(result.finishTime.has_value());
    QCOMPARE(*result.finishTime, 1.14);

    const auto leaderboard = players.getLeaderboard();
    QCOMPARE(static_cast<int>(leaderboard.size()), 1);
    QCOMPARE(leaderboard.front().username, QString("winner"));
    QCOMPARE(leaderboard.front().moves, 1);
    QCOMPARE(leaderboard.front().time, 1.14);
    QVERIFY(!players.movePlayer("winner", "right", grid, {2, 1}, 1000, 3000).success);
}

void LabirinPlayerTest::movementRejectsWallsAndInvalidDirections()
{
    jule::labirin::PlayerManager players;
    const jule::labirin::MazeGrid grid = {
        {1, 1, 1},
        {1, 0, 1},
        {1, 1, 1}
    };
    QVERIFY(players.addPlayer("viewer", {1, 1}, {}, 1000).success);

    const auto invalidDirection = players.movePlayer(
        "viewer", "north-east", grid, {1, 1}, 1000, 2000);
    QVERIFY(!invalidDirection.success);
    QCOMPARE(invalidDirection.reason, QString("invalid_direction"));

    const auto wallHit = players.movePlayer(
        "viewer", "up", grid, {1, 1}, 1000, 2000);
    QVERIFY(!wallHit.success);
    QCOMPARE(wallHit.reason, QString("wall_hit"));
    QCOMPARE(players.getPlayer("viewer")->x, 1);
    QCOMPARE(players.getPlayer("viewer")->y, 1);
}

void LabirinPlayerTest::acceptsOnlySafeAvatarUrls()
{
    jule::labirin::PlayerManager players;
    const auto accepted = players.addPlayer(
        "avatar-user", {1, 1}, "https://example.com/avatar.jpg", 1000);
    const auto rejected = players.addPlayer(
        "fallback-user", {1, 1}, "javascript:alert(1)", 1000);

    QVERIFY(accepted.player->avatarUrl.has_value());
    QCOMPARE(*accepted.player->avatarUrl, QString("https://example.com/avatar.jpg"));
    QVERIFY(!rejected.player->avatarUrl.has_value());
    QVERIFY(!rejected.player->icon.isEmpty());
    QVERIFY(players.getLeaderboard().empty());
}

void LabirinPlayerTest::appliesConsecutiveMovesWithoutCooldown()
{
    jule::labirin::PlayerManager players;
    const jule::labirin::MazeGrid grid = {
        {1, 1, 1, 1, 1, 1},
        {1, 0, 0, 0, 0, 0},
        {1, 1, 1, 1, 1, 1}
    };
    players.addPlayer("quick-player", {1, 1}, {}, 1000);

    QCOMPARE(players.movePlayer("quick-player", "right", grid, {5, 1}, 1000, 1000).moved, true);
    QCOMPARE(players.movePlayer("quick-player", "!d", grid, {5, 1}, 1000, 1000).moved, true);
    QCOMPARE(players.movePlayer("quick-player", "kanan", grid, {5, 1}, 1000, 1000).moved, true);
    const auto player = players.getPlayer("@QUICK-PLAYER");
    QVERIFY(player.has_value());
    QCOMPARE(player->x, 4);
    QCOMPARE(player->y, 1);
    QCOMPARE(player->moveCount, 3);
}

QTEST_GUILESS_MAIN(LabirinPlayerTest)

#include "labirin_player_test.moc"
