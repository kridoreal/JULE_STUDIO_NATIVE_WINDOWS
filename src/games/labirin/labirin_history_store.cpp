#include "labirin_history_store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QList>
#include <QPair>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace jule::labirin {
namespace {

constexpr int kSchemaVersion = 1;
constexpr qsizetype kMaximumFileBytes = 8 * 1024 * 1024;
constexpr qsizetype kMaximumGames = 100;
constexpr qsizetype kMaximumPlayersPerGame = 1000;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

QString normalizeUsername(QString username)
{
    username = username.trimmed();
    while (username.startsWith(QLatin1Char('@'))) {
        username.remove(0, 1);
    }
    return username.left(80).trimmed();
}

QVariantMap statsToVariant(
    const QString &username,
    const QString &displayName,
    int gamesPlayed,
    int wins,
    double bestTimeRaw,
    qint64 totalMoves,
    const QString &lastPlayed)
{
    const QString bestTime = bestTimeRaw >= 999999
        ? QStringLiteral("-")
        : QStringLiteral("%1s").arg(QString::number(bestTimeRaw, 'g', 15));
    return {
        {"username", username},
        {"displayName", displayName},
        {"gamesPlayed", gamesPlayed},
        {"wins", wins},
        {"bestTime", bestTime},
        {"bestTimeRaw", bestTimeRaw},
        {"totalMoves", totalMoves},
        {"lastPlayed", lastPlayed}
    };
}

struct PlayerTotals
{
    QString username;
    QString displayName;
    int gamesPlayed = 0;
    int wins = 0;
    double bestTimeRaw = 999999;
    qint64 totalMoves = 0;
    QString lastPlayed;
};

QHash<QString, PlayerTotals> aggregatePlayers(const QJsonArray &games)
{
    QHash<QString, PlayerTotals> totals;
    for (const QJsonValue &gameValue : games) {
        const QJsonObject game = gameValue.toObject();
        const QString lastPlayed = game.value("recordedAt").toString();
        const QJsonArray players = game.value("players").toArray();
        for (const QJsonValue &playerValue : players) {
            const QJsonObject player = playerValue.toObject();
            const QString username = normalizeUsername(player.value("username").toString());
            if (username.isEmpty()) {
                continue;
            }

            const QString key = username.toCaseFolded();
            PlayerTotals &entry = totals[key];
            if (entry.gamesPlayed == 0) {
                entry.username = username;
            }
            entry.displayName = player.value("displayName").toString(username);
            ++entry.gamesPlayed;
            entry.lastPlayed = lastPlayed;

            const int moves = player.value("moveCount").toInt();
            if (moves > 0) {
                entry.totalMoves += moves;
            }
            if (player.value("finishRank").toInt() == 1) {
                ++entry.wins;
            }
            const QJsonValue finishTime = player.value("finishTime");
            if (finishTime.isDouble() && std::isfinite(finishTime.toDouble()) &&
                finishTime.toDouble() >= 0) {
                entry.bestTimeRaw = std::min(entry.bestTimeRaw, finishTime.toDouble());
            }
        }
    }
    return totals;
}

QJsonArray readGames(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        return {};
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail("Could not open the Labirin history file.");
    }
    if (file.size() <= 0 || file.size() > kMaximumFileBytes) {
        fail("Labirin history file has an invalid size.");
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail("Labirin history file is not valid JSON.");
    }

    const QJsonObject root = document.object();
    const QJsonValue schemaVersion = root.value("schemaVersion");
    if (!schemaVersion.isDouble() ||
        schemaVersion.toDouble() != static_cast<double>(kSchemaVersion) ||
        !root.value("games").isArray()) {
        fail("Labirin history schema is not supported.");
    }
    const QJsonArray games = root.value("games").toArray();
    if (games.size() > kMaximumGames) {
        fail("Labirin history contains too many game records.");
    }

    QSet<QString> sessionIds;
    for (const QJsonValue &value : games) {
        if (!value.isObject()) {
            fail("Labirin history contains an invalid game record.");
        }
        const QJsonObject game = value.toObject();
        const QString sessionId = game.value("sessionId").toString();
        const QString recordedAt = game.value("recordedAt").toString();
        if (!game.value("sessionId").isString() || sessionId.isEmpty() ||
            sessionId.size() > 200 ||
            sessionIds.contains(sessionId) ||
            !game.value("recordedAt").isString() ||
            !QDateTime::fromString(recordedAt, Qt::ISODate).isValid() ||
            !game.value("players").isArray() ||
            game.value("players").toArray().size() > kMaximumPlayersPerGame) {
            fail("Labirin history contains an invalid game record.");
        }
        sessionIds.insert(sessionId);
        for (const QJsonValue &playerValue : game.value("players").toArray()) {
            if (!playerValue.isObject()) {
                fail("Labirin history contains an invalid player record.");
            }
            const QJsonObject player = playerValue.toObject();
            const QJsonValue moveCount = player.value("moveCount");
            const double moveCountValue = moveCount.toDouble(-1);
            if (!player.value("username").isString() ||
                !player.value("displayName").isString() ||
                !moveCount.isDouble() || moveCountValue < 0 ||
                moveCountValue > std::numeric_limits<int>::max() ||
                std::floor(moveCountValue) != moveCountValue) {
                fail("Labirin history contains an invalid player record.");
            }
            const QJsonValue finishRank = player.value("finishRank");
            if (!finishRank.isUndefined() && !finishRank.isNull() &&
                (!finishRank.isDouble() || !std::isfinite(finishRank.toDouble()) ||
                 finishRank.toDouble() < 1 ||
                 finishRank.toDouble() > kMaximumPlayersPerGame ||
                 std::floor(finishRank.toDouble()) != finishRank.toDouble())) {
                fail("Labirin history contains an invalid finish rank.");
            }
            const QJsonValue finishTime = player.value("finishTime");
            if (!finishTime.isUndefined() && !finishTime.isNull() &&
                (!finishTime.isDouble() || !std::isfinite(finishTime.toDouble()) ||
                 finishTime.toDouble() < 0)) {
                fail("Labirin history contains an invalid finish time.");
            }
        }
    }
    return games;
}

void writeGames(const QString &filePath, const QJsonArray &games)
{
    const QString parentDirectory = QFileInfo(filePath).absolutePath();
    if (!QDir().mkpath(parentDirectory)) {
        fail("Could not create the Labirin history directory.");
    }

    const QJsonObject root = {
        {"schemaVersion", kSchemaVersion},
        {"games", games}
    };
    const QByteArray contents = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (contents.size() > kMaximumFileBytes) {
        fail("Labirin history exceeds the supported storage size.");
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open the Labirin history file for writing.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write the complete Labirin history file.");
    }
    if (!file.commit()) {
        fail("Could not atomically replace the Labirin history file.");
    }
}

} // namespace

LabirinHistoryStore::LabirinHistoryStore(QString filePath)
    : filePath_(std::move(filePath))
{
    if (filePath_.isEmpty() || !QFileInfo(filePath_).isAbsolute()) {
        fail("Labirin history storage requires an absolute file path.");
    }
}

bool LabirinHistoryStore::recordGameResult(const QVariantMap &summary)
{
    const QJsonObject input = QJsonDocument::fromVariant(QVariant(summary)).object();
    const QString sessionId = input.value("sessionId").toString().trimmed();
    const QJsonArray sourcePlayers = input.value("players").toArray();
    if (sessionId.isEmpty() || sessionId.size() > 200 ||
        !input.value("players").isArray() ||
        sourcePlayers.size() > kMaximumPlayersPerGame) {
        fail("Labirin game result is invalid.");
    }

    QJsonArray games = readGames(filePath_);
    for (const QJsonValue &game : games) {
        if (game.toObject().value("sessionId").toString() == sessionId) {
            return false;
        }
    }

    QJsonArray players;
    for (const QJsonValue &playerValue : sourcePlayers) {
        if (!playerValue.isObject()) {
            fail("Labirin game result contains an invalid player.");
        }
        const QJsonObject sourcePlayer = playerValue.toObject();
        if (!sourcePlayer.value("username").isString()) {
            fail("Labirin game result contains an invalid player.");
        }
        const QString username = normalizeUsername(sourcePlayer.value("username").toString());
        if (username.isEmpty()) {
            continue;
        }

        const QJsonValue moveCountValue = sourcePlayer.value("moveCount");
        const double moveCountNumber = moveCountValue.toDouble(0);
        if (!moveCountValue.isDouble() || !std::isfinite(moveCountNumber) ||
            moveCountNumber < 0 ||
            moveCountNumber > std::numeric_limits<int>::max() ||
            std::floor(moveCountNumber) != moveCountNumber) {
            fail("Labirin game result contains an invalid move count.");
        }
        QJsonObject player = {
            {"username", username},
            {"displayName", sourcePlayer.value("displayName").toString(username)},
            {"moveCount", static_cast<int>(moveCountNumber)}
        };
        const QJsonValue finishRank = sourcePlayer.value("finishRank");
        if (!finishRank.isUndefined() && !finishRank.isNull() &&
            (!finishRank.isDouble() || !std::isfinite(finishRank.toDouble()) ||
             finishRank.toDouble() < 1 ||
             finishRank.toDouble() > kMaximumPlayersPerGame ||
             std::floor(finishRank.toDouble()) != finishRank.toDouble())) {
            fail("Labirin game result contains an invalid finish rank.");
        }
        if (finishRank.isDouble() && !finishRank.isNull()) {
            player.insert("finishRank", finishRank.toInt());
        }
        const QJsonValue finishTime = sourcePlayer.value("finishTime");
        if (!finishTime.isUndefined() && !finishTime.isNull() &&
            (!finishTime.isDouble() || !std::isfinite(finishTime.toDouble()) ||
             finishTime.toDouble() < 0)) {
            fail("Labirin game result contains an invalid finish time.");
        }
        if (finishTime.isDouble() && !finishTime.isNull()) {
            player.insert("finishTime", finishTime.toDouble());
        }
        players.push_back(player);
    }

    QJsonObject game = {
        {"sessionId", sessionId},
        {"recordedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"players", players}
    };
    games.push_back(game);
    while (games.size() > kMaximumGames) {
        games.removeAt(0);
    }
    while (games.size() > 1) {
        const QJsonObject root = {{"schemaVersion", kSchemaVersion}, {"games", games}};
        if (QJsonDocument(root).toJson(QJsonDocument::Compact).size() <= kMaximumFileBytes) {
            break;
        }
        games.removeAt(0);
    }
    writeGames(filePath_, games);
    return true;
}

QVariantList LabirinHistoryStore::leaderboard(int limit) const
{
    const QJsonArray games = readGames(filePath_);
    const QHash<QString, PlayerTotals> totals = aggregatePlayers(games);
    QList<QPair<QString, PlayerTotals>> ordered;
    ordered.reserve(totals.size());
    for (auto iterator = totals.cbegin(); iterator != totals.cend(); ++iterator) {
        ordered.push_back({iterator.key(), iterator.value()});
    }

    std::sort(ordered.begin(), ordered.end(), [](const auto &left, const auto &right) {
        const PlayerTotals &a = left.second;
        const PlayerTotals &b = right.second;
        if (a.wins != b.wins) return a.wins > b.wins;
        if (a.bestTimeRaw != b.bestTimeRaw) return a.bestTimeRaw < b.bestTimeRaw;
        if (a.totalMoves != b.totalMoves) return a.totalMoves < b.totalMoves;
        return left.first < right.first;
    });

    const int safeLimit = std::clamp(limit, 1, 100);
    QVariantList result;
    const int count = std::min(safeLimit, static_cast<int>(ordered.size()));
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        const PlayerTotals &entry = ordered[index].second;
        QVariantMap item = statsToVariant(
            entry.username,
            entry.displayName,
            entry.gamesPlayed,
            entry.wins,
            entry.bestTimeRaw,
            entry.totalMoves,
            entry.lastPlayed);
        item.insert("rank", index + 1);
        result.push_back(item);
    }
    return result;
}

std::optional<QVariantMap> LabirinHistoryStore::playerStats(const QString &rawUsername) const
{
    const QString username = normalizeUsername(rawUsername);
    if (username.isEmpty()) {
        return std::nullopt;
    }

    const QJsonArray games = readGames(filePath_);
    const QHash<QString, PlayerTotals> totals = aggregatePlayers(games);
    const auto iterator = totals.constFind(username.toCaseFolded());
    if (iterator == totals.cend()) {
        return std::nullopt;
    }

    const PlayerTotals &entry = iterator.value();
    return statsToVariant(
        entry.username,
        entry.displayName,
        entry.gamesPlayed,
        entry.wins,
        entry.bestTimeRaw,
        entry.totalMoves,
        entry.lastPlayed);
}

} // namespace jule::labirin
