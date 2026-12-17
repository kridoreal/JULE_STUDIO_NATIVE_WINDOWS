#include "labirin_game_engine.h"

#include <QDateTime>
#include <QUuid>
#include <QVariantList>

#include <algorithm>
#include <cmath>
#include <utility>

namespace jule::labirin {
namespace {

constexpr int kLobbyDurationSeconds = 60;
constexpr int kCountdownSeconds = 3;
constexpr int kCelebrationDurationMs = 12000;

QVariantMap pointToVariant(Point point)
{
    return {
        {"x", point.x},
        {"y", point.y}
    };
}

QVariantMap playerToVariant(const Player &player)
{
    return {
        {"userId", player.userId},
        {"username", player.username},
        {"displayName", player.displayName},
        {"x", player.x},
        {"y", player.y},
        {"color", player.color},
        {"icon", player.icon},
        {"avatarUrl", player.avatarUrl ? QVariant(*player.avatarUrl) : QVariant()},
        {"joinedAt", player.joinedAt},
        {"moveCount", player.moveCount},
        {"finishTime", player.finishTime ? QVariant(*player.finishTime) : QVariant()},
        {"finishRank", player.finishRank ? QVariant(*player.finishRank) : QVariant()},
        {"status", player.status == PlayerStatus::Playing
            ? "playing"
            : player.status == PlayerStatus::Finished ? "finished" : "eliminated"}
    };
}

QVariantList playersToVariant(const std::vector<Player> &players)
{
    QVariantList result;
    result.reserve(static_cast<qsizetype>(players.size()));
    for (const Player &player : players) {
        result.push_back(playerToVariant(player));
    }
    return result;
}

QVariantList leaderboardToVariant(const std::vector<LeaderboardEntry> &leaderboard)
{
    QVariantList result;
    result.reserve(static_cast<qsizetype>(leaderboard.size()));
    for (const LeaderboardEntry &entry : leaderboard) {
        result.push_back(QVariantMap{
            {"rank", entry.rank},
            {"username", entry.username},
            {"time", entry.time},
            {"moves", entry.moves},
            {"color", entry.color},
            {"icon", entry.icon},
            {"avatarUrl", entry.avatarUrl ? QVariant(*entry.avatarUrl) : QVariant()}
        });
    }
    return result;
}

QVariantList gridToVariant(const MazeGrid &grid)
{
    QVariantList rows;
    rows.reserve(static_cast<qsizetype>(grid.size()));
    for (const std::vector<int> &row : grid) {
        QVariantList cells;
        cells.reserve(static_cast<qsizetype>(row.size()));
        for (const int cell : row) {
            cells.push_back(cell);
        }
        rows.push_back(cells);
    }
    return rows;
}

QString makeSessionId()
{
    return "labirin_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

LabirinGameEngine::LabirinGameEngine(QObject *parent)
    : LabirinGameEngine([] {
        return QDateTime::currentMSecsSinceEpoch();
    }, parent)
{
}

LabirinGameEngine::LabirinGameEngine(Clock clock, QObject *parent)
    : QObject(parent),
      clock_(std::move(clock))
{
    if (!clock_) {
        clock_ = [] {
            return QDateTime::currentMSecsSinceEpoch();
        };
    }

    phaseTimer_.setInterval(1000);
    celebrationTimer_.setSingleShot(true);
    connect(&phaseTimer_, &QTimer::timeout,
            this, &LabirinGameEngine::onSecondTick);
    connect(&celebrationTimer_, &QTimer::timeout,
            this, &LabirinGameEngine::onCelebrationFinished);
}

GameOperationResult LabirinGameEngine::start(const QString &initiator, int customSize)
{
    if (isActive()) {
        return {
            .reason = "game_already_active",
            .message = "Game LABIRIN sedang berlangsung."
        };
    }

    resetInternal();
    MazeGenerator generator;
    maze_ = generator.generate(customSize);
    sessionId_ = makeSessionId();
    status_ = GameStatus::Lobby;
    lobbyCountdown_ = kLobbyDurationSeconds;
    emitEvent("LABIRIN_GAME_STARTED", {
        {"size", maze_->width},
        {"countdown", lobbyCountdown_},
        {"initiator", initiator}
    });
    phaseTimer_.start();

    return {
        .success = true,
        .message = QString("Arena Labirin %1x%1 dibuka.")
            .arg(maze_->width)
    };
}

PlayerResult LabirinGameEngine::join(
    const QString &username,
    const QString &avatarUrl,
    const QString &platform,
    const QString &platformUserId)
{
    if (!isActive()) {
        return {.reason = "game_not_active"};
    }
    if (!isLobby()) {
        return {.reason = "registration_closed"};
    }

    PlayerResult result = playerManager_.addPlayer(
        username, maze_->start, avatarUrl, clock_(), platform, platformUserId);
    if (!result.success) {
        return result;
    }

    const int totalPlayers = playerManager_.count();
    emitEvent("LABIRIN_PLAYER_JOINED", {
        {"player", playerToVariant(*result.player)},
        {"total", totalPlayers}
    });
    emitEvent("LABIRIN_POINT_REWARD", {
        {"username", result.player->username},
        {"points", 10},
        {"reason", "Partisipasi Labirin"},
        {"identity", QVariantMap{
            {"platform", result.player->platform},
            {"platformUserId", result.player->platformUserId},
            {"username", result.player->username},
            {"displayName", result.player->displayName}
        }},
        {"idempotencyKey", "labirin_join_" + sessionId_ + "_" + result.player->username}
    });
    return result;
}

PlayerResult LabirinGameEngine::movePlayer(
    const QString &username,
    const QString &direction)
{
    if (!isPlaying()) {
        return {.reason = "race_not_active"};
    }

    PlayerResult result = playerManager_.movePlayer(
        username, direction, maze_->grid, maze_->exit, gameStartedAt_, clock_());
    if (!result.success) {
        return result;
    }

    emitEvent("LABIRIN_PLAYER_MOVED", {
        {"username", result.player->username},
        {"x", result.player->x},
        {"y", result.player->y},
        {"direction", result.direction},
        {"moveCount", result.player->moveCount}
    });
    if (result.finished) {
        finishPlayer(*result.player);
    }
    return result;
}

GameOperationResult LabirinGameEngine::stop(const QString &stoppedBy)
{
    if (!isActive()) {
        return {
            .reason = "game_not_active",
            .message = "Tidak ada game Labirin yang sedang berjalan."
        };
    }

    const bool wasPlaying = isPlaying();
    clearTimers();
    if (wasPlaying) {
        emitEvent("LABIRIN_GAME_RESULT_READY", gameResultSummary());
    }
    emitEvent("LABIRIN_GAME_STOPPED", {{"stoppedBy", stoppedBy}});
    resetInternal();
    status_ = GameStatus::Idle;
    return {
        .success = true,
        .message = "Game Labirin berhasil dihentikan."
    };
}

GameOperationResult LabirinGameEngine::reset()
{
    clearTimers();
    resetInternal();
    status_ = GameStatus::Idle;
    emitEvent("LABIRIN_GAME_ENDED", {{"reset", true}});
    return {
        .success = true,
        .message = "Game Labirin berhasil di-reset."
    };
}

GameStatus LabirinGameEngine::status() const
{
    return status_;
}

bool LabirinGameEngine::isActive() const
{
    return status_ != GameStatus::Idle;
}

bool LabirinGameEngine::isLobby() const
{
    return status_ == GameStatus::Lobby;
}

bool LabirinGameEngine::isPlaying() const
{
    return status_ == GameStatus::Playing;
}

const std::optional<Maze> &LabirinGameEngine::currentMaze() const
{
    return maze_;
}

const PlayerManager &LabirinGameEngine::players() const
{
    return playerManager_;
}

QVariantMap LabirinGameEngine::publicState() const
{
    const int size = maze_ ? maze_->width : 21;
    const qint64 now = clock_();
    double realElapsed = elapsedSeconds_;
    if (isPlaying() && gameStartedAt_ > 0) {
        realElapsed = std::round(
            static_cast<double>(std::max<qint64>(0, now - gameStartedAt_)) / 100.0) / 10.0;
    }

    QVariantMap mazeState;
    if (maze_) {
        mazeState = {
            {"grid", gridToVariant(maze_->grid)},
            {"start", pointToVariant(maze_->start)},
            {"exit", pointToVariant(maze_->exit)},
            {"shortestPathLength", maze_->shortestPathLength}
        };
    }

    const std::vector<Player> allPlayers = playerManager_.getAllPlayers();
    const std::vector<Player> finishers = playerManager_.getFinishers();
    const int countdown = status_ == GameStatus::Lobby
        ? lobbyCountdown_
        : status_ == GameStatus::Countdown ? countdownValue_ : 0;

    return {
        {"game", "labirin"},
        {"status", status_ == GameStatus::Idle ? "idle"
            : status_ == GameStatus::Lobby ? "lobby"
            : status_ == GameStatus::Countdown ? "countdown"
            : status_ == GameStatus::Playing ? "playing" : "finished"},
        {"size", QVariantMap{{"width", size}, {"height", size}}},
        {"maze", maze_ ? QVariant(mazeState) : QVariant()},
        {"players", playersToVariant(allPlayers)},
        {"totalPlayers", static_cast<int>(allPlayers.size())},
        {"finishersCount", static_cast<int>(finishers.size())},
        {"winner", winner_.isEmpty() ? QVariant() : QVariant(winner_)},
        {"countdown", countdown},
        {"elapsedSeconds", realElapsed},
        {"leaderboard", leaderboardToVariant(playerManager_.getLeaderboard())},
        {"allTimeLeaderboard", QVariantList{}},
        {"updatedAt", now}
    };
}

void LabirinGameEngine::onSecondTick()
{
    if (status_ == GameStatus::Lobby) {
        --lobbyCountdown_;
        emitEvent("LABIRIN_LOBBY_TICK", {
            {"countdown", lobbyCountdown_},
            {"players", playerManager_.count()}
        });
        if (lobbyCountdown_ <= 0) {
            startCountdown();
        }
        return;
    }

    if (status_ == GameStatus::Countdown) {
        --countdownValue_;
        emitEvent("LABIRIN_COUNTDOWN_TICK", {{"countdown", countdownValue_}});
        if (countdownValue_ <= 0) {
            startRace();
        }
        return;
    }

    if (isPlaying()) {
        elapsedSeconds_ = static_cast<int>(
            std::max<qint64>(0, clock_() - gameStartedAt_) / 1000);
        emitEvent("LABIRIN_RACE_TICK", {{"elapsed", elapsedSeconds_}});
        return;
    }

    phaseTimer_.stop();
}

void LabirinGameEngine::onCelebrationFinished()
{
    if (status_ == GameStatus::Finished) {
        reset();
    }
}

void LabirinGameEngine::startCountdown()
{
    phaseTimer_.stop();
    if (playerManager_.count() == 0) {
        resetInternal();
        status_ = GameStatus::Idle;
        emitEvent("LABIRIN_GAME_ENDED", {
            {"reset", true},
            {"reason", "no_players"}
        });
        return;
    }

    status_ = GameStatus::Countdown;
    countdownValue_ = kCountdownSeconds;
    emitEvent("LABIRIN_COUNTDOWN_START", {{"countdown", countdownValue_}});
    phaseTimer_.start();
}

void LabirinGameEngine::startRace()
{
    status_ = GameStatus::Playing;
    gameStartedAt_ = clock_();
    elapsedSeconds_ = 0;
    emitEvent("LABIRIN_RACE_START", {{"totalPlayers", playerManager_.count()}});
    phaseTimer_.start();
}

void LabirinGameEngine::finishPlayer(const Player &player)
{
    const int rank = player.finishRank.value_or(0);
    emitEvent("LABIRIN_PLAYER_FINISHED", {
        {"rank", rank},
        {"player", playerToVariant(player)},
        {"time", player.finishTime.value_or(0)},
        {"moves", player.moveCount}
    });

    if (rank == 1) {
        winner_ = {
            {"username", player.username},
            {"displayName", player.displayName},
            {"color", player.color},
            {"icon", player.icon},
            {"finishTime", *player.finishTime},
            {"moveCount", player.moveCount},
            {"points", 1000}
        };
        emitEvent("LABIRIN_WINNER_DECLARED", {{"winner", winner_}});
    }

    if (playerManager_.getFinishers().size() >= playerManager_.getAllPlayers().size()) {
        finishGame();
    }
}

void LabirinGameEngine::finishGame()
{
    phaseTimer_.stop();
    status_ = GameStatus::Finished;
    QVariantList finishRewards;
    for (const Player &player : playerManager_.getFinishers()) {
        const int rank = player.finishRank.value_or(0);
        int rewardPoints = 100;
        QString rewardDescription = QString("Finish Labirin #%1").arg(rank);
        QString rewardId = "fin";
        if (rank == 1) {
            rewardPoints = 1000;
            rewardDescription = QString("Juara 1 Labirin (%1s)")
                .arg(player.finishTime.value_or(0));
            rewardId = "win";
        } else if (rank == 2) {
            rewardPoints = 500;
            rewardDescription = QString("Runner Up Labirin (%1s)")
                .arg(player.finishTime.value_or(0));
            rewardId = "r2";
        } else if (rank == 3) {
            rewardPoints = 300;
            rewardDescription = QString("Top 3 Labirin (%1s)")
                .arg(player.finishTime.value_or(0));
            rewardId = "r3";
        }
        finishRewards.push_back(QVariantMap{
            {"username", player.username},
            {"points", rewardPoints},
            {"reason", rewardDescription},
            {"identity", QVariantMap{
                {"platform", player.platform},
                {"platformUserId", player.platformUserId},
                {"username", player.username},
                {"displayName", player.displayName}
            }},
            {"idempotencyKey",
             "labirin_" + rewardId + "_" + sessionId_ + "_" + player.username}
        });
        if (finishRewards.size() == 50) {
            emit pointRewardsBatch(finishRewards);
            finishRewards.clear();
        }
    }
    if (!finishRewards.isEmpty()) {
        emit pointRewardsBatch(finishRewards);
    }
    emitEvent("LABIRIN_GAME_RESULT_READY", gameResultSummary());
    emitEvent("LABIRIN_GAME_ENDED", {
        {"winner", winner_.isEmpty() ? QVariant() : QVariant(winner_)},
        {"leaderboard", leaderboardToVariant(playerManager_.getLeaderboard())}
    });
    celebrationTimer_.start(kCelebrationDurationMs);
}

void LabirinGameEngine::resetInternal()
{
    clearTimers();
    playerManager_.clear();
    maze_.reset();
    lobbyCountdown_ = kLobbyDurationSeconds;
    countdownValue_ = kCountdownSeconds;
    gameStartedAt_ = 0;
    elapsedSeconds_ = 0;
    sessionId_.clear();
    winner_.clear();
}

void LabirinGameEngine::clearTimers()
{
    phaseTimer_.stop();
    celebrationTimer_.stop();
}

void LabirinGameEngine::emitEvent(const QString &name, const QVariantMap &payload)
{
    QVariantMap eventPayload = payload;
    eventPayload.insert("game", "labirin");
    eventPayload.insert("status", publicState().value("status"));
    emit eventOccurred(name, eventPayload);
}

QVariantMap LabirinGameEngine::gameResultSummary() const
{
    const std::vector<Player> allPlayers = playerManager_.getAllPlayers();
    const std::vector<Player> finishers = playerManager_.getFinishers();
    return {
        {"players", playersToVariant(allPlayers)},
        {"winner", winner_.isEmpty() ? QVariant() : QVariant(winner_)},
        {"finishersCount", static_cast<int>(finishers.size())},
        {"totalPlayers", static_cast<int>(allPlayers.size())},
        {"sessionId", sessionId_}
    };
}

} // namespace jule::labirin
