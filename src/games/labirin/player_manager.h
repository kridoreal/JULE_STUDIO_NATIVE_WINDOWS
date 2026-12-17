#pragma once

#include "maze_generator.h"

#include <QHash>
#include <QString>

#include <optional>
#include <vector>

namespace jule::labirin {

enum class PlayerStatus
{
    Playing,
    Finished,
    Eliminated
};

struct Player
{
    QString userId;
    QString username;
    QString displayName;
    QString platform;
    QString platformUserId;
    int x = 0;
    int y = 0;
    QString color;
    QString icon;
    std::optional<QString> avatarUrl;
    qint64 joinedAt = 0;
    int moveCount = 0;
    std::optional<double> finishTime;
    std::optional<int> finishRank;
    PlayerStatus status = PlayerStatus::Playing;
};

struct PlayerResult
{
    bool success = false;
    QString reason;
    std::optional<Player> player;
    bool moved = false;
    bool finished = false;
    int rank = 0;
    std::optional<double> finishTime;
    int moveCount = 0;
    QString direction;
};

struct LeaderboardEntry
{
    int rank = 0;
    QString username;
    double time = 0;
    int moves = 0;
    QString color;
    QString icon;
    std::optional<QString> avatarUrl;
};

class PlayerManager final
{
public:
    PlayerResult addPlayer(
        const QString &rawUsername,
        Point startPosition,
        const QString &avatarUrl = {},
        qint64 nowMs = -1,
        const QString &platform = {},
        const QString &platformUserId = {});

    PlayerResult movePlayer(
        const QString &rawUsername,
        const QString &rawDirection,
        const MazeGrid &grid,
        Point exitPosition,
        qint64 gameStartedAtMs,
        qint64 nowMs = -1);

    std::optional<Player> getPlayer(const QString &rawUsername) const;
    std::vector<Player> getAllPlayers() const;
    std::vector<Player> getFinishers() const;
    std::vector<LeaderboardEntry> getLeaderboard() const;
    int count() const;
    void clear();

private:
    static QString normalizeUsername(const QString &rawUsername);
    static std::optional<QString> validateAvatarUrl(const QString &value);

    QHash<QString, Player> players_;
    std::vector<QString> joinOrder_;
    std::vector<QString> finisherOrder_;
    std::size_t colorIndex_ = 0;
    std::size_t avatarIndex_ = 0;
};

} // namespace jule::labirin
