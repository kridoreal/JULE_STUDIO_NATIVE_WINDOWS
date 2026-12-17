#include "siapa_history_store.h"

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
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace jule::games {
namespace {

constexpr int kSchemaVersion = 1;
constexpr qsizetype kMaximumFileBytes = 8 * 1024 * 1024;
constexpr qsizetype kMaximumGames = 100;
constexpr qsizetype kMaximumPlayersPerGame = 1000;
constexpr int kMaximumPoints = 1000000000;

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

QJsonArray readGames(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        return {};
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail("Could not open the Siapa history file.");
    }
    if (file.size() <= 0 || file.size() > kMaximumFileBytes) {
        fail("Siapa history file has an invalid size.");
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail("Siapa history file is not valid JSON.");
    }

    const QJsonObject root = document.object();
    const QJsonValue schemaVersion = root.value("schemaVersion");
    const QJsonValue gamesValue = root.value("games");
    if (!schemaVersion.isDouble() ||
        schemaVersion.toDouble() != static_cast<double>(kSchemaVersion) ||
        !gamesValue.isArray()) {
        fail("Siapa history schema is not supported.");
    }
    const QJsonArray games = gamesValue.toArray();
    if (games.size() > kMaximumGames) {
        fail("Siapa history contains too many game records.");
    }

    QSet<QString> sessionIds;
    for (const QJsonValue &gameValue : games) {
        if (!gameValue.isObject()) {
            fail("Siapa history contains an invalid game record.");
        }
        const QJsonObject game = gameValue.toObject();
        const QString sessionId = game.value("sessionId").toString();
        const QString recordedAt = game.value("recordedAt").toString();
        const QJsonValue rounds = game.value("totalRounds");
        const QJsonValue completed = game.value("completed");
        const QJsonValue playersValue = game.value("players");
        if (!game.value("sessionId").isString() || sessionId.isEmpty() ||
            sessionId.size() > 200 || sessionIds.contains(sessionId) ||
            !game.value("recordedAt").isString() ||
            !QDateTime::fromString(recordedAt, Qt::ISODate).isValid() ||
            !rounds.isDouble() || rounds.toInt(-1) < 1 ||
            !completed.isBool() || !playersValue.isArray() ||
            playersValue.toArray().isEmpty() ||
            playersValue.toArray().size() > kMaximumPlayersPerGame) {
            fail("Siapa history contains an invalid game record.");
        }
        sessionIds.insert(sessionId);

        QSet<QString> playerKeys;
        for (const QJsonValue &playerValue : playersValue.toArray()) {
            if (!playerValue.isObject()) {
                fail("Siapa history contains an invalid player record.");
            }
            const QJsonObject player = playerValue.toObject();
            const QString username = normalizeUsername(
                player.value("username").toString());
            const QJsonValue points = player.value("points");
            const QJsonValue rank = player.value("rank");
            const QJsonValue survivedRounds = player.value("survivedRounds");
            if (!player.value("username").isString() || username.isEmpty() ||
                !player.value("displayName").isString() ||
                !points.isDouble() || points.toInt(-1) < 0 ||
                points.toDouble() > kMaximumPoints ||
                std::floor(points.toDouble()) != points.toDouble() ||
                !rank.isDouble() || rank.toInt(-1) < 0 ||
                rank.toInt(-1) > kMaximumPlayersPerGame ||
                !survivedRounds.isDouble() || survivedRounds.toInt(-1) < 0 ||
                survivedRounds.toInt(-1) > kMaximumPlayersPerGame) {
                fail("Siapa history contains an invalid player record.");
            }
            const QString playerKey = username.toCaseFolded();
            if (playerKeys.contains(playerKey)) {
                fail("Siapa history contains duplicate players.");
            }
            playerKeys.insert(playerKey);
        }
    }
    return games;
}

void writeGames(const QString &filePath, const QJsonArray &games)
{
    const QString parentDirectory = QFileInfo(filePath).absolutePath();
    if (!QDir().mkpath(parentDirectory)) {
        fail("Could not create the Siapa history directory.");
    }
    const QByteArray contents = QJsonDocument(QJsonObject{
        {"schemaVersion", kSchemaVersion},
        {"games", games}
    }).toJson(QJsonDocument::Compact);
    if (contents.size() > kMaximumFileBytes) {
        fail("Siapa history exceeds the supported storage size.");
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open the Siapa history file for writing.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write the complete Siapa history file.");
    }
    if (!file.commit()) {
        fail("Could not atomically replace the Siapa history file.");
    }
}

struct PlayerTotals
{
    QString username;
    QString displayName;
    qint64 totalPoints = 0;
    int gamesPlayed = 0;
    int wins = 0;
    int top3 = 0;
    qint64 totalSurvivalRounds = 0;
    int bestRank = std::numeric_limits<int>::max();
    QString lastPlayed;
};

QHash<QString, PlayerTotals> aggregatePlayers(const QJsonArray &games)
{
    QHash<QString, PlayerTotals> totals;
    for (const QJsonValue &gameValue : games) {
        const QJsonObject game = gameValue.toObject();
        const QString recordedAt = game.value("recordedAt").toString();
        for (const QJsonValue &playerValue : game.value("players").toArray()) {
            const QJsonObject player = playerValue.toObject();
            const QString username = normalizeUsername(
                player.value("username").toString());
            const QString key = username.toCaseFolded();
            PlayerTotals &entry = totals[key];
            if (entry.gamesPlayed == 0) {
                entry.username = username;
            }
            entry.displayName = player.value("displayName").toString(username);
            entry.totalPoints += player.value("points").toInt();
            entry.totalSurvivalRounds += player.value("survivedRounds").toInt();
            ++entry.gamesPlayed;
            entry.lastPlayed = recordedAt;
            const int rank = player.value("rank").toInt();
            if (rank == 1) {
                ++entry.wins;
            }
            if (rank >= 1 && rank <= 3) {
                ++entry.top3;
            }
            if (rank > 0) {
                entry.bestRank = std::min(entry.bestRank, rank);
            }
        }
    }
    return totals;
}

} // namespace

SiapaHistoryStore::SiapaHistoryStore(QString filePath)
    : filePath_(std::move(filePath))
{
    if (filePath_.isEmpty() || !QFileInfo(filePath_).isAbsolute()) {
        fail("Siapa history storage requires an absolute file path.");
    }
}

bool SiapaHistoryStore::recordGameResult(
    const QString &rawSessionId,
    const QVariantList &sourcePlayers,
    int totalRounds,
    bool completed)
{
    const QString sessionId = rawSessionId.trimmed();
    if (sessionId.isEmpty() || sessionId.size() > 200 ||
        totalRounds < 1 || sourcePlayers.isEmpty() ||
        sourcePlayers.size() > kMaximumPlayersPerGame) {
        fail("Siapa game result is invalid.");
    }

    QJsonArray games = readGames(filePath_);
    for (const QJsonValue &game : games) {
        if (game.toObject().value("sessionId").toString() == sessionId) {
            return false;
        }
    }

    QJsonArray players;
    QSet<QString> playerKeys;
    for (const QVariant &playerValue : sourcePlayers) {
        if (!playerValue.canConvert<QVariantMap>()) {
            fail("Siapa game result contains an invalid player.");
        }
        const QVariantMap sourcePlayer = playerValue.toMap();
        const QString username = normalizeUsername(
            sourcePlayer.value("username").toString());
        QString displayName = sourcePlayer.value("displayName").toString().trimmed();
        if (displayName.isEmpty()) {
            displayName = username;
        }
        bool pointsValid = false;
        bool rankValid = false;
        bool survivedRoundsValid = false;
        const int points = sourcePlayer.value("points").toInt(&pointsValid);
        const int rank = sourcePlayer.value("rank").toInt(&rankValid);
        const int survivedRounds =
            sourcePlayer.value("survivedRounds").toInt(&survivedRoundsValid);
        const QString key = username.toCaseFolded();
        if (username.isEmpty() || displayName.size() > 120 ||
            !pointsValid || !rankValid || !survivedRoundsValid ||
            points < 0 || points > kMaximumPoints ||
            rank < 0 || rank > kMaximumPlayersPerGame ||
            survivedRounds < 0 || survivedRounds > kMaximumPlayersPerGame ||
            playerKeys.contains(key)) {
            fail("Siapa game result contains invalid or duplicate player data.");
        }
        playerKeys.insert(key);
        players.push_back(QJsonObject{
            {"username", username},
            {"displayName", displayName},
            {"points", points},
            {"rank", rank},
            {"survivedRounds", survivedRounds}
        });
    }

    games.push_back(QJsonObject{
        {"sessionId", sessionId},
        {"recordedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"totalRounds", totalRounds},
        {"completed", completed},
        {"players", players}
    });
    while (games.size() > kMaximumGames) {
        games.removeAt(0);
    }
    while (games.size() > 1) {
        const QByteArray contents = QJsonDocument(QJsonObject{
            {"schemaVersion", kSchemaVersion},
            {"games", games}
        }).toJson(QJsonDocument::Compact);
        if (contents.size() <= kMaximumFileBytes) {
            break;
        }
        games.removeAt(0);
    }
    writeGames(filePath_, games);
    return true;
}

QVariantList SiapaHistoryStore::leaderboard(
    int limit,
    const QString &sortBy) const
{
    const QHash<QString, PlayerTotals> totals = aggregatePlayers(readGames(filePath_));

    QList<QPair<QString, PlayerTotals>> ordered;
    ordered.reserve(totals.size());
    for (auto iterator = totals.cbegin(); iterator != totals.cend(); ++iterator) {
        ordered.push_back({iterator.key(), iterator.value()});
    }
    const QStringList supportedSorts = {
        QStringLiteral("total_points"),
        QStringLiteral("wins"),
        QStringLiteral("total_survival_rounds")
    };
    const QString sortKey = supportedSorts.contains(sortBy)
        ? sortBy
        : QStringLiteral("total_points");
    std::sort(ordered.begin(), ordered.end(), [sortKey](const auto &left, const auto &right) {
        const PlayerTotals &a = left.second;
        const PlayerTotals &b = right.second;
        if (sortKey == "wins" && a.wins != b.wins) {
            return a.wins > b.wins;
        }
        if (sortKey == "total_survival_rounds" &&
            a.totalSurvivalRounds != b.totalSurvivalRounds) {
            return a.totalSurvivalRounds > b.totalSurvivalRounds;
        }
        if (sortKey == "total_points" && a.totalPoints != b.totalPoints) {
            return a.totalPoints > b.totalPoints;
        }
        if (a.wins != b.wins) return a.wins > b.wins;
        if (a.totalPoints != b.totalPoints) return a.totalPoints > b.totalPoints;
        return left.first < right.first;
    });

    const int safeLimit = std::clamp(limit, 1, 100);
    const int count = std::min(safeLimit, static_cast<int>(ordered.size()));
    QVariantList result;
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        const PlayerTotals &entry = ordered.at(index).second;
        result.push_back(QVariantMap{
            {"rank", index + 1},
            {"username", entry.username},
            {"displayName", entry.displayName},
            {"totalPoints", entry.totalPoints},
            {"gamesPlayed", entry.gamesPlayed},
            {"wins", entry.wins},
            {"top3", entry.top3},
            {"bestRank", entry.bestRank == std::numeric_limits<int>::max()
                 ? QVariant(QStringLiteral("-"))
                 : QVariant(entry.bestRank)},
            {"totalSurvivalRounds", entry.totalSurvivalRounds},
            {"lastPlayed", entry.lastPlayed}
        });
    }
    return result;
}

QVariantMap SiapaHistoryStore::playerStats(const QString &rawUsername) const
{
    const QString username = normalizeUsername(rawUsername);
    if (username.isEmpty()) {
        fail("Siapa player stats require a username.");
    }

    const QHash<QString, PlayerTotals> totals = aggregatePlayers(readGames(filePath_));
    const PlayerTotals entry = totals.value(username.toCaseFolded());
    const bool found = totals.contains(username.toCaseFolded());
    return {
        {"username", found ? entry.username : username},
        {"displayName", found ? entry.displayName : username},
        {"totalPoints", entry.totalPoints},
        {"gamesPlayed", entry.gamesPlayed},
        {"wins", entry.wins},
        {"top3", entry.top3},
        {"bestRank", entry.bestRank == std::numeric_limits<int>::max()
             ? QVariant(QStringLiteral("-"))
             : QVariant(entry.bestRank)},
        {"totalSurvivalRounds", entry.totalSurvivalRounds}
    };
}

} // namespace jule::games
