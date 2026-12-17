#include "player_manager.h"

#include <QDateTime>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace jule::labirin {
namespace {

const std::array<QString, 12> kPlayerColors = {
    "#06b6d4", "#ec4899", "#10b981", "#f59e0b",
    "#8b5cf6", "#3b82f6", "#ef4444", "#14b8a6",
    "#f97316", "#84cc16", "#e11d48", "#a855f7"
};

const std::array<QString, 16> kPlayerAvatars = {
    "🏃", "🦊", "🐱", "🤖", "🚀", "⚡", "🐯", "🐼",
    "🦁", "🐸", "👾", "🏎️", "🐺", "🥷", "🦄", "🎯"
};

bool isValidGrid(const MazeGrid &grid)
{
    if (grid.empty() || grid.front().empty()) {
        return false;
    }

    const std::size_t width = grid.front().size();
    const std::size_t maxDimension =
        static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (grid.size() > maxDimension || width > maxDimension) {
        return false;
    }
    return std::all_of(grid.begin(), grid.end(), [width](const auto &row) {
        return row.size() == width;
    });
}

} // namespace

PlayerResult PlayerManager::addPlayer(
    const QString &rawUsername,
    Point startPosition,
    const QString &avatarUrl,
    qint64 nowMs,
    const QString &platform,
    const QString &platformUserId)
{
    const QString username = normalizeUsername(rawUsername);
    if (username.isEmpty()) {
        return {.reason = "invalid_username"};
    }
    if (startPosition.x < 0 || startPosition.y < 0) {
        return {.reason = "invalid_position"};
    }

    const QString key = username.toCaseFolded();
    const auto existing = players_.constFind(key);
    if (existing != players_.cend()) {
        return {
            .reason = "already_joined",
            .player = existing.value()
        };
    }

    if (nowMs < 0) {
        nowMs = QDateTime::currentMSecsSinceEpoch();
    }

    Player player;
    player.userId = "p_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    player.username = username;
    player.displayName = username;
    player.platform = platform.trimmed().toLower();
    if (player.platform != "tiktok" && player.platform != "youtube" &&
        player.platform != "simulasi") {
        player.platform = "youtube";
    }
    player.platformUserId = platformUserId.trimmed().isEmpty()
        ? username
        : platformUserId.trimmed();
    player.x = startPosition.x;
    player.y = startPosition.y;
    player.color = kPlayerColors[colorIndex_++ % kPlayerColors.size()];
    player.icon = kPlayerAvatars[avatarIndex_++ % kPlayerAvatars.size()];
    player.avatarUrl = validateAvatarUrl(avatarUrl);
    player.joinedAt = nowMs;

    players_.insert(key, player);
    joinOrder_.push_back(key);
    return {
        .success = true,
        .player = std::move(player)
    };
}

PlayerResult PlayerManager::movePlayer(
    const QString &rawUsername,
    const QString &rawDirection,
    const MazeGrid &grid,
    Point exitPosition,
    qint64 gameStartedAtMs,
    qint64 nowMs)
{
    if (rawUsername.isEmpty() || rawDirection.isEmpty() || !isValidGrid(grid)) {
        return {.reason = "invalid_params"};
    }

    const QString key = normalizeUsername(rawUsername).toCaseFolded();
    auto iterator = players_.find(key);
    if (iterator == players_.end()) {
        return {.reason = "not_joined"};
    }

    Player &player = iterator.value();
    if (player.status != PlayerStatus::Playing) {
        return {
            .reason = "already_finished",
            .player = player
        };
    }

    QString direction = rawDirection.trimmed().toLower();
    if (direction.startsWith('!')) {
        direction.remove(0, 1);
    }

    int dx = 0;
    int dy = 0;
    if (direction == "atas" || direction == "up" || direction == "w") {
        dy = -1;
    } else if (direction == "bawah" || direction == "down" || direction == "s") {
        dy = 1;
    } else if (direction == "kiri" || direction == "left" || direction == "a") {
        dx = -1;
    } else if (direction == "kanan" || direction == "right" || direction == "d") {
        dx = 1;
    } else {
        return {.reason = "invalid_direction"};
    }

    const long long nextXValue = static_cast<long long>(player.x) + dx;
    const long long nextYValue = static_cast<long long>(player.y) + dy;
    const int height = static_cast<int>(grid.size());
    const int width = static_cast<int>(grid.front().size());
    if (nextXValue < 0 || nextXValue >= width ||
        nextYValue < 0 || nextYValue >= height) {
        return {
            .reason = "wall_hit",
            .player = player,
            .direction = direction
        };
    }
    const int nextX = static_cast<int>(nextXValue);
    const int nextY = static_cast<int>(nextYValue);
    if (grid[nextY][nextX] == 1) {
        return {
            .reason = "wall_hit",
            .player = player,
            .direction = direction
        };
    }

    if (nowMs < 0) {
        nowMs = QDateTime::currentMSecsSinceEpoch();
    }

    player.x = nextX;
    player.y = nextY;
    ++player.moveCount;

    const bool finished = nextX == exitPosition.x && nextY == exitPosition.y;
    if (finished) {
        player.status = PlayerStatus::Finished;
        const double elapsed = std::max(
            0.1,
            static_cast<double>(nowMs - gameStartedAtMs) / 1000.0);
        player.finishTime = std::round(elapsed * 100.0) / 100.0;
        finisherOrder_.push_back(key);
        player.finishRank = static_cast<int>(finisherOrder_.size());
    }

    return {
        .success = true,
        .player = player,
        .moved = true,
        .finished = finished,
        .rank = player.finishRank.value_or(0),
        .finishTime = player.finishTime,
        .moveCount = player.moveCount,
        .direction = direction
    };
}

std::optional<Player> PlayerManager::getPlayer(const QString &rawUsername) const
{
    if (rawUsername.isEmpty()) {
        return std::nullopt;
    }

    const auto iterator = players_.constFind(normalizeUsername(rawUsername).toCaseFolded());
    if (iterator == players_.cend()) {
        return std::nullopt;
    }
    return iterator.value();
}

std::vector<Player> PlayerManager::getAllPlayers() const
{
    std::vector<Player> players;
    players.reserve(joinOrder_.size());
    for (const QString &key : joinOrder_) {
        const auto iterator = players_.constFind(key);
        if (iterator != players_.cend()) {
            players.push_back(iterator.value());
        }
    }
    return players;
}

std::vector<Player> PlayerManager::getFinishers() const
{
    std::vector<Player> finishers;
    finishers.reserve(finisherOrder_.size());
    for (const QString &key : finisherOrder_) {
        const auto iterator = players_.constFind(key);
        if (iterator != players_.cend()) {
            finishers.push_back(iterator.value());
        }
    }
    return finishers;
}

std::vector<LeaderboardEntry> PlayerManager::getLeaderboard() const
{
    std::vector<LeaderboardEntry> leaderboard;
    leaderboard.reserve(finisherOrder_.size());
    for (std::size_t index = 0; index < finisherOrder_.size(); ++index) {
        const auto iterator = players_.constFind(finisherOrder_[index]);
        if (iterator == players_.cend() || !iterator->finishTime) {
            continue;
        }

        const Player &player = iterator.value();
        leaderboard.push_back({
            .rank = static_cast<int>(index + 1),
            .username = player.username,
            .time = *player.finishTime,
            .moves = player.moveCount,
            .color = player.color,
            .icon = player.icon,
            .avatarUrl = player.avatarUrl
        });
    }
    return leaderboard;
}

int PlayerManager::count() const
{
    return players_.size();
}

void PlayerManager::clear()
{
    players_.clear();
    joinOrder_.clear();
    finisherOrder_.clear();
    colorIndex_ = 0;
    avatarIndex_ = 0;
}

QString PlayerManager::normalizeUsername(const QString &rawUsername)
{
    QString username = rawUsername;
    while (username.startsWith('@')) {
        username.remove(0, 1);
    }
    return username.trimmed();
}

std::optional<QString> PlayerManager::validateAvatarUrl(const QString &value)
{
    const QString candidate = value.trimmed();
    if (candidate.isEmpty()) {
        return std::nullopt;
    }

    const QUrl url(candidate);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || (scheme != "http" && scheme != "https") ||
        url.host().isEmpty() || !url.userName().isEmpty() || !url.password().isEmpty()) {
        return std::nullopt;
    }
    return url.toString(QUrl::FullyEncoded);
}

} // namespace jule::labirin
