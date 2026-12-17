#include "siapa_engine.h"
#include "siapa_history_store.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <exception>

namespace jule::games {
namespace {

constexpr int kArenaCapacity = 1000;
constexpr int kLobbyMinimumSeconds = 10;
constexpr int kLobbyMaximumSeconds = 300;
constexpr int kPreparingSeconds = 30;
constexpr int kRoundSeconds = 30;
constexpr int kEliminationSeconds = 4;
constexpr int kCooldownSeconds = 30;
constexpr int kWinnerSeconds = 10;
constexpr int kRoundBaseReward = 5;

const QStringList kChallenges = {
    QStringLiteral("CHOOSE"),
    QStringLiteral("NUMBER"),
    QStringLiteral("FREEZE"),
    QStringLiteral("METEOR"),
    QStringLiteral("DUEL"),
    QStringLiteral("SURVIVAL")
};

const QVariantList kColors = {
    QVariantMap{{"label", "MERAH"}, {"color", "#ef4444"}},
    QVariantMap{{"label", "BIRU"}, {"color", "#3b82f6"}},
    QVariantMap{{"label", "HIJAU"}, {"color", "#10b981"}},
    QVariantMap{{"label", "UNGU"}, {"color", "#a855f7"}},
    QVariantMap{{"label", "KUNING"}, {"color", "#fbbf24"}},
    QVariantMap{{"label", "ORANYE"}, {"color", "#f97316"}},
    QVariantMap{{"label", "TOSKA"}, {"color", "#14b8a6"}},
    QVariantMap{{"label", "PINK"}, {"color", "#ec4899"}}
};

int randomIndex(int upperBound)
{
    return QRandomGenerator::system()->bounded(upperBound);
}

} // namespace

SiapaEngine::SiapaEngine(QObject *parent)
    : QObject(parent)
{
    ticker_.setInterval(1000);
    connect(&ticker_, &QTimer::timeout, this, &SiapaEngine::tick);
}

void SiapaEngine::setHistoryStore(SiapaHistoryStore *historyStore)
{
    historyStore_ = historyStore;
    leaderboard_.clear();
    if (!historyStore_) {
        return;
    }
    try {
        leaderboard_ = historyStore_->leaderboard(10);
    } catch (const std::exception &error) {
        emit historyError(QString::fromLocal8Bit(error.what()));
    }
}

SiapaResult SiapaEngine::startLobby(const QString &initiator, int lobbySeconds)
{
    if (isActive()) {
        return {false, QStringLiteral("Game Siapa sedang berlangsung.")};
    }

    clearGame();
    sessionId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    initiator_ = initiator.trimmed().isEmpty()
        ? QStringLiteral("Streamer")
        : initiator.trimmed();
    lobbyDuration_ = std::clamp(
        lobbySeconds == 0 ? 60 : lobbySeconds,
        kLobbyMinimumSeconds,
        kLobbyMaximumSeconds);
    lobbyCountdown_ = lobbyDuration_;
    phaseCountdown_ = 0;
    status_ = QStringLiteral("lobby");
    ticker_.start();
    publish();
    return {
        true,
        QStringLiteral("Arena SIAPA dibuka oleh %1. Pendaftaran berlangsung %2 detik.")
            .arg(initiator_)
            .arg(lobbyDuration_)
    };
}

SiapaResult SiapaEngine::join(
    const QString &username,
    const QString &platform,
    const QString &platformUserId)
{
    if (!isLobby()) {
        return {false, QStringLiteral("Pendaftaran SIAPA sudah ditutup.")};
    }

    const QString name = username.trimmed().remove(QRegularExpression(QStringLiteral("^@+")));
    if (name.isEmpty()) {
        return {false, QStringLiteral("Username tidak valid.")};
    }
    const QString key = normalizedName(name);
    if (playerIndices_.contains(key)) {
        return {false, QStringLiteral("Kamu sudah terdaftar di arena ini.")};
    }
    if (players_.size() >= kArenaCapacity) {
        return {false, QStringLiteral("Kapasitas arena penuh.")};
    }

    playerIndices_.insert(key, players_.size());
    Player player;
    player.key = key;
    player.username = name;
    player.platform = platform.trimmed().toLower();
    if (player.platform != "tiktok" && player.platform != "youtube" &&
        player.platform != "simulasi") {
        player.platform = "youtube";
    }
    player.platformUserId = platformUserId.trimmed().isEmpty()
        ? name
        : platformUserId.trimmed();
    players_.push_back(player);
    emitPointReward(players_.last(), QStringLiteral("join"));
    recentJoined_.push_back(name);
    if (recentJoined_.size() > 15) {
        recentJoined_.removeFirst();
    }
    publish();
    return {true, QStringLiteral("%1 bergabung di arena.").arg(name)};
}

bool SiapaEngine::handlePlayerInput(
    const QString &username,
    const QString &action)
{
    if (status_ != "running" || action.trimmed().isEmpty()) {
        return false;
    }

    const QString key = normalizedName(username);
    const auto index = playerIndices_.constFind(key);
    if (index == playerIndices_.cend()) {
        return false;
    }
    Player &player = players_[index.value()];
    if (!player.alive) {
        return false;
    }

    const QString input = action.trimmed().toLower();
    const QString challenge = currentRound_.challenge.value("id").toString();
    if (challenge == "CHOOSE") {
        if (input == "!kiri" || input == "kiri") {
            player.action = QStringLiteral("kiri");
        } else if (input == "!kanan" || input == "kanan") {
            player.action = QStringLiteral("kanan");
        } else if (input.size() == 1 && input.at(0) >= '1' && input.at(0) <= '4') {
            const QVariantList choices =
                currentRound_.challenge.value("choices").toList();
            if (choices.isEmpty() &&
                (input == "1" || input == "2")) {
                player.action = input == "1"
                    ? QStringLiteral("kiri")
                    : QStringLiteral("kanan");
            } else {
                const int choiceIndex = input.at(0).digitValue() - 1;
                if (choiceIndex < 0 ||
                    choiceIndex >= static_cast<int>(choices.size())) {
                    return false;
                }
                const QString choice =
                    choices.at(choiceIndex).toString().trimmed().toLower();
                if (choice == "kiri" || choice == "!kiri" ||
                    choice == "kanan" || choice == "!kanan") {
                    player.action = choice.startsWith("!")
                        ? choice.mid(1)
                        : choice;
                } else {
                    return false;
                }
            }
        } else {
            return false;
        }
    } else if (challenge == "NUMBER" || challenge == "METEOR" ||
               challenge == "FINAL_DUEL") {
        QString choice = input;
        if (input.size() != 1) {
            const QRegularExpressionMatch match =
                QRegularExpression(QStringLiteral("^!pilih\\s+([1-4])$")).match(input);
            if (!match.hasMatch()) {
                return false;
            }
            choice = match.captured(1);
        }
        if (choice.size() != 1 || choice.at(0) < QLatin1Char('1') ||
            choice.at(0) > QLatin1Char('4')) {
            return false;
        }
        player.action = choice;
    } else if (challenge == "FREEZE" || challenge == "SURVIVAL" ||
               challenge == "DUEL") {
        QString choice = input;
        if (input.size() != 1) {
            const QRegularExpressionMatch match =
                QRegularExpression(QStringLiteral("^!pilih\\s+([1-4])$")).match(input);
            if (!match.hasMatch()) {
                return false;
            }
            choice = match.captured(1);
        }
        if (choice.size() != 1 || choice.at(0) < QLatin1Char('1') ||
            choice.at(0) > QLatin1Char('4')) {
            return false;
        }
        player.action = choice;
    } else {
        return false;
    }
    publish();
    return true;
}

SiapaResult SiapaEngine::stop(const QString &stoppedBy)
{
    if (!isActive()) {
        return {false, QStringLiteral("Tidak ada game SIAPA yang sedang berjalan.")};
    }
    const QString operatorName = stoppedBy.trimmed().isEmpty()
        ? QStringLiteral("Streamer")
        : stoppedBy.trimmed();
    if (status_ != "lobby" && !players_.isEmpty()) {
        persistResult(false);
        emitPointRewardsBatch(QStringLiteral("stop"));
    }
    clearGame();
    publish();
    return {
        true,
        QStringLiteral("Game SIAPA dihentikan oleh %1.").arg(operatorName)
    };
}

SiapaResult SiapaEngine::reset()
{
    clearGame();
    publish();
    return {true, QStringLiteral("Game SIAPA di-reset.")};
}

bool SiapaEngine::isActive() const
{
    return status_ != "idle";
}

bool SiapaEngine::isLobby() const
{
    return status_ == "lobby";
}

QString SiapaEngine::status() const
{
    return status_;
}

QVariantList SiapaEngine::leaderboard(
    int limit,
    const QString &sortBy) const
{
    return historyStore_
        ? historyStore_->leaderboard(limit, sortBy)
        : QVariantList();
}

QVariantMap SiapaEngine::playerStats(const QString &username) const
{
    return historyStore_ ? historyStore_->playerStats(username) : QVariantMap();
}

bool SiapaEngine::hasHistoryStore() const
{
    return historyStore_ != nullptr;
}

QVariantMap SiapaEngine::publicState() const
{
    const int aliveCount = static_cast<int>(alivePlayers_.size());
    QVariantList survivors;
    QVariantList finalPlayers;
    for (const QString &key : alivePlayers_) {
        const auto index = playerIndices_.constFind(key);
        if (index != playerIndices_.cend()) {
            const Player &player = players_.at(index.value());
            survivors.push_back(player.username);
            if (aliveCount <= 2) {
                finalPlayers.push_back(playerJson(player));
            }
        }
    }

    const int roundNumber = currentRound_.number;
    const int totalRounds = std::max(1, static_cast<int>(schedule_.size()));
    int countdown = 0;
    int totalCountdown = 30;
    if (status_ == "lobby") {
        countdown = lobbyCountdown_;
        totalCountdown = lobbyDuration_;
    } else if (status_ == "preparing" || status_ == "eliminating" ||
               status_ == "cooldown" || status_ == "winner") {
        countdown = phaseCountdown_;
        totalCountdown = phaseDuration_;
    } else if (status_ == "running") {
        countdown = phaseCountdown_;
        totalCountdown = kRoundSeconds;
    }

    return {
        {"game", "siapa"},
        {"status", status_},
        {"round", roundNumber},
        {"totalRounds", totalRounds},
        {"players", players_.size()},
        {"alive", aliveCount},
        {"eliminated", eliminatedPlayers_.size()},
        {"targetSurvivors", currentRound_.number > 0
             ? QVariant(std::max(1, std::min(
                   currentRound_.targetSurvivors, std::max(1, aliveCount - 1))))
             : QVariant()},
        {"countdown", countdown},
        {"totalCountdown", totalCountdown},
        {"nextRound", status_ == "cooldown" || status_ == "preparing"
             ? QVariant(currentRoundIndex_ + 1)
             : QVariant()},
        {"currentChallenge", currentRound_.challenge},
        {"lastEliminated", lastEliminated_},
        {"lastRoundResult", lastRoundResult_},
        {"recentJoined", recentJoined_},
        {"finalPlayers", aliveCount <= 2 ? QVariant(finalPlayers) : QVariantList()},
        {"survivors", survivors},
        {"winner", winner_},
        {"runnerUp", runnerUp_},
        {"leaderboard", leaderboard_},
        {"updatedAt", QDateTime::currentMSecsSinceEpoch()}
    };
}

void SiapaEngine::tick()
{
    if (status_ == "lobby") {
        if (--lobbyCountdown_ <= 0) {
            closeLobby();
        } else {
            publish();
        }
        return;
    }

    if (status_ == "preparing" || status_ == "running" ||
        status_ == "eliminating" || status_ == "cooldown" ||
        status_ == "winner") {
        if (--phaseCountdown_ > 0) {
            publish();
            return;
        }
        if (status_ == "preparing") {
            startRound();
        } else if (status_ == "running") {
            finishRound();
        } else if (status_ == "eliminating") {
            if (alivePlayers_.size() <= 1) {
                finishGame();
            } else {
                startCooldown();
            }
        } else if (status_ == "cooldown") {
            startPreparing();
        } else if (status_ == "winner") {
            clearGame();
            publish();
        }
    }
}

void SiapaEngine::closeLobby()
{
    ticker_.stop();
    if (players_.size() < 2) {
        clearGame();
        publish();
        return;
    }
    for (const Player &player : players_) {
        alivePlayers_.push_back(player.key);
    }
    schedule_ = makeSchedule(players_.size());
    currentRoundIndex_ = 0;
    startPreparing();
}

void SiapaEngine::startPreparing()
{
    if (alivePlayers_.size() <= 1) {
        finishGame();
        return;
    }
    status_ = QStringLiteral("preparing");
    phaseCountdown_ = kPreparingSeconds;
    phaseDuration_ = kPreparingSeconds;
    if (alivePlayers_.size() == 2) {
        currentRound_ = {
            currentRoundIndex_ + 1,
            1,
            makeChallenge(QStringLiteral("FINAL_DUEL"))
        };
    } else if (currentRoundIndex_ < schedule_.size()) {
        currentRound_ = schedule_.at(currentRoundIndex_);
    } else {
        currentRound_ = {
            currentRoundIndex_ + 1,
            std::max(1, static_cast<int>(alivePlayers_.size()) / 2),
            makeChallenge(QStringLiteral("SURVIVAL"))
        };
    }
    ticker_.start();
    publish();
}

void SiapaEngine::startRound()
{
    if (alivePlayers_.size() <= 1) {
        finishGame();
        return;
    }
    status_ = QStringLiteral("running");
    phaseCountdown_ = kRoundSeconds;
    phaseDuration_ = kRoundSeconds;
    for (Player &player : players_) {
        if (player.alive) {
            player.action.clear();
        }
    }
    ticker_.start();
    publish();
}

void SiapaEngine::finishRound()
{
    status_ = QStringLiteral("eliminating");
    QStringList ranked;
    QStringList matching;
    QStringList remaining;
    const QString challenge = currentRound_.challenge.value("id").toString();
    QString safeChoice;
    QString detail;

    if (challenge == "CHOOSE") {
        safeChoice = randomIndex(2) == 0 ? QStringLiteral("kiri") : QStringLiteral("kanan");
        const QString dangerChoice = safeChoice == "kiri"
            ? QStringLiteral("kanan")
            : QStringLiteral("kiri");
        for (const QString &key : alivePlayers_) {
            const Player &player = players_.at(playerIndices_.value(key));
            const QString choice = player.action.isEmpty()
                ? (randomIndex(2) == 0 ? safeChoice : dangerChoice)
                : player.action;
            (choice == safeChoice ? matching : remaining).push_back(key);
        }
        detail = QStringLiteral("Zona aman: %1.").arg(safeChoice.toUpper());
    } else if (challenge == "NUMBER" || challenge == "METEOR" ||
               challenge == "FINAL_DUEL") {
        const QString safeNumber = QString::number(randomIndex(4) + 1);
        safeChoice = QStringLiteral("Zona %1").arg(
            currentRound_.challenge.value("choices").toList()
                .value(safeNumber.toInt() - 1).toMap().value("label").toString());
        for (const QString &key : alivePlayers_) {
            const Player &player = players_.at(playerIndices_.value(key));
            (player.action == safeNumber ? matching : remaining).push_back(key);
        }
        currentRound_.challenge.insert("safeChoiceIndex", safeNumber);
        detail = QStringLiteral("Zona aman: %1 (!pilih %2).")
            .arg(safeChoice, safeNumber);
    } else if (challenge == "DUEL") {
        QStringList shuffled = alivePlayers_;
        shuffle(shuffled);
        for (qsizetype index = 0; index < shuffled.size(); index += 2) {
            if (index + 1 < shuffled.size()) {
                const qsizetype winnerIndex = index + randomIndex(2);
                matching.push_back(shuffled.at(winnerIndex));
                remaining.push_back(shuffled.at(winnerIndex == index
                    ? index + 1
                    : index));
            } else {
                matching.push_back(shuffled.at(index));
            }
        }
        detail = QStringLiteral("Duel 1 lawan 1 selesai.");
    } else {
        matching = alivePlayers_;
        detail = QStringLiteral("Survivor dipilih secara acak.");
    }

    shuffle(matching);
    shuffle(remaining);
    ranked = matching + remaining;
    const int target = std::max(
        1,
        std::min(
            currentRound_.targetSurvivors,
            static_cast<int>(alivePlayers_.size()) - 1));
    const QStringList survivors = ranked.mid(0, target);
    const QStringList eliminated = ranked.mid(target);

    alivePlayers_ = survivors;
    lastEliminated_.clear();
    for (qsizetype index = 0; index < eliminated.size(); ++index) {
        Player &player = players_[playerIndices_.value(eliminated.at(index))];
        player.alive = false;
        player.rank = target + 1 + static_cast<int>(index);
        eliminatedPlayers_.push_back(player.key);
        if (lastEliminated_.size() < 15) {
            lastEliminated_.push_back(QVariantMap{
                {"username", player.username},
                {"rank", player.rank},
                {"round", currentRound_.number}
            });
        }
    }

    const int reward = std::min(50, kRoundBaseReward * currentRound_.number);
    for (const QString &key : alivePlayers_) {
        Player &player = players_[playerIndices_.value(key)];
        ++player.survivedRounds;
        player.points += reward;
    }
    lastRoundResult_ = {
        {"round", currentRound_.number},
        {"detail", detail},
        {"safeChoice", safeChoice.isEmpty() ? QVariant() : QVariant(safeChoice.toUpper())},
        {"safeChoiceIndex", currentRound_.challenge.value("safeChoiceIndex")},
        {"choiceOptions", currentRound_.challenge.value("choices")},
        {"eliminatedCount", eliminated.size()},
        {"survivorCount", survivors.size()},
        {"survivorReward", reward}
    };

    ++currentRoundIndex_;
    phaseCountdown_ = kEliminationSeconds;
    phaseDuration_ = kEliminationSeconds;
    ticker_.start();
    publish();
}

void SiapaEngine::startCooldown()
{
    status_ = QStringLiteral("cooldown");
    phaseCountdown_ = kCooldownSeconds;
    phaseDuration_ = kCooldownSeconds;
    ticker_.start();
    publish();
}

void SiapaEngine::finishGame()
{
    ticker_.stop();
    if (alivePlayers_.isEmpty()) {
        clearGame();
        publish();
        return;
    }

    QStringList ranking = alivePlayers_;
    shuffle(ranking);
    const QString winnerKey = ranking.takeFirst();
    Player &winner = players_[playerIndices_.value(winnerKey)];
    winner.rank = 1;
    winner.points += 100;
    winner_ = playerJson(winner);

    QString runnerUpKey;
    for (const Player &player : players_) {
        if (player.rank == 2) {
            runnerUpKey = player.key;
            break;
        }
    }
    if (runnerUpKey.isEmpty() && !ranking.isEmpty()) {
        runnerUpKey = ranking.first();
    }
    if (!runnerUpKey.isEmpty()) {
        Player &runnerUp = players_[playerIndices_.value(runnerUpKey)];
        runnerUp.alive = false;
        runnerUp.rank = 2;
        runnerUp.points += 50;
        runnerUp_ = playerJson(runnerUp);
    }
    for (Player &player : players_) {
        if (player.rank == 3) {
            player.points += 25;
            break;
        }
    }

    emitPointRewardsBatch(QStringLiteral("result"));
    persistResult(true);
    status_ = QStringLiteral("winner");
    phaseCountdown_ = kWinnerSeconds;
    phaseDuration_ = kWinnerSeconds;
    ticker_.start();
    publish();
}

void SiapaEngine::persistResult(bool completed)
{
    if (!historyStore_ || sessionId_.isEmpty() || players_.isEmpty()) {
        return;
    }

    QVariantList resultPlayers;
    resultPlayers.reserve(players_.size());
    for (const Player &player : players_) {
        resultPlayers.push_back(playerJson(player));
    }
    try {
        historyStore_->recordGameResult(
            sessionId_,
            resultPlayers,
            std::max(1, currentRound_.number),
            completed);
        leaderboard_ = historyStore_->leaderboard(10);
    } catch (const std::exception &error) {
        emit historyError(QString::fromLocal8Bit(error.what()));
    }
}

QVariantMap SiapaEngine::makePointReward(
    Player &player,
    const QString &stage)
{
    const int points = player.points - player.cloudPointsAwarded;
    if (points <= 0) {
        return {};
    }

    player.cloudPointsAwarded = player.points;
    QString description;
    if (stage == QStringLiteral("join")) {
        description = QStringLiteral("Partisipasi SIAPA (pendaftaran)");
    } else if (player.rank == 1) {
        description = QStringLiteral("Juara 1 SIAPA (+%1 poin)").arg(points);
    } else if (player.rank == 2) {
        description = QStringLiteral("Runner Up SIAPA (+%1 poin)").arg(points);
    } else if (player.rank == 3) {
        description = QStringLiteral("Top 3 SIAPA (+%1 poin)").arg(points);
    } else {
        description = QStringLiteral("Partisipasi SIAPA (+%1 poin)").arg(points);
    }
    const QString eventId = QStringLiteral("siapa_%1_%2_%3")
        .arg(stage, sessionId_, player.username);
    return {
        {"identity", QVariantMap{
            {"platform", player.platform},
            {"platformUserId", player.platformUserId},
            {"username", player.username},
            {"displayName", player.username}
        }},
        {"points", points},
        {"reason", description},
        {"eventId", eventId},
        {"idempotencyKey", eventId}
    };
}

void SiapaEngine::emitPointReward(Player &player, const QString &stage)
{
    const QVariantMap reward = makePointReward(player, stage);
    if (!reward.isEmpty()) {
        emit pointReward(reward);
    }
}

void SiapaEngine::emitPointRewardsBatch(const QString &stage)
{
    QVariantList batch;
    for (Player &player : players_) {
        const QVariantMap reward = makePointReward(player, stage);
        if (reward.isEmpty()) {
            continue;
        }
        batch.push_back(reward);
        if (batch.size() == 50) {
            emit pointRewardsBatch(batch);
            batch.clear();
        }
    }
    if (!batch.isEmpty()) {
        emit pointRewardsBatch(batch);
    }
}

void SiapaEngine::clearGame()
{
    ticker_.stop();
    status_ = QStringLiteral("idle");
    sessionId_.clear();
    initiator_ = QStringLiteral("Streamer");
    lobbyCountdown_ = 0;
    lobbyDuration_ = 60;
    phaseCountdown_ = 0;
    phaseDuration_ = 30;
    currentRoundIndex_ = 0;
    players_.clear();
    playerIndices_.clear();
    alivePlayers_.clear();
    eliminatedPlayers_.clear();
    schedule_.clear();
    currentRound_ = {};
    recentJoined_.clear();
    lastEliminated_.clear();
    lastRoundResult_.clear();
    winner_.clear();
    runnerUp_.clear();
}

void SiapaEngine::publish()
{
    emit stateChanged();
}

QVariantMap SiapaEngine::playerJson(const Player &player) const
{
    return {
        {"username", player.username},
        {"displayName", player.username},
        {"points", player.points},
        {"alive", player.alive},
        {"eliminated", !player.alive},
        {"rank", player.rank},
        {"survivedRounds", player.survivedRounds},
        {"currentAction", player.action}
    };
}

QVector<SiapaEngine::Round> SiapaEngine::makeSchedule(int totalPlayers) const
{
    QVector<int> targets;
    if (totalPlayers == 2) {
        targets = {1};
    } else if (totalPlayers == 3) {
        targets = {2, 1};
    } else if (totalPlayers <= 10) {
        const int middle = std::max(3, totalPlayers * 55 / 100);
        targets.push_back(middle);
        if (middle > 3) {
            targets.push_back(3);
        }
        targets.push_back(2);
        targets.push_back(1);
    } else if (totalPlayers <= 50) {
        targets = {totalPlayers * 60 / 100, totalPlayers * 35 / 100,
                   std::min(10, totalPlayers * 18 / 100), 2, 1};
    } else if (totalPlayers <= 100) {
        targets = {totalPlayers * 65 / 100, totalPlayers * 40 / 100,
                   totalPlayers * 22 / 100, 10, 2, 1};
    } else if (totalPlayers <= 500) {
        targets = {totalPlayers * 65 / 100, totalPlayers * 40 / 100,
                   totalPlayers * 22 / 100, totalPlayers / 10, 12, 2, 1};
    } else {
        targets = {totalPlayers * 65 / 100, totalPlayers * 42 / 100,
                   totalPlayers / 4, totalPlayers * 12 / 100, 40, 12, 2, 1};
    }

    QVector<int> cleanTargets;
    int last = totalPlayers;
    for (const int target : targets) {
        if (target < last && target >= 1) {
            cleanTargets.push_back(target);
            last = target;
        }
    }
    if (cleanTargets.isEmpty() || cleanTargets.last() != 1) {
        cleanTargets.push_back(1);
    }

    QStringList challenges = kChallenges;
    shuffle(challenges);
    QVector<Round> result;
    result.reserve(cleanTargets.size());
    int challengeIndex = 0;
    for (qsizetype index = 0; index < cleanTargets.size(); ++index) {
        const QString id = cleanTargets.at(index) == 1
            ? QStringLiteral("FINAL_DUEL")
            : challenges.at(challengeIndex++ % challenges.size());
        result.push_back({
            static_cast<int>(index + 1),
            cleanTargets.at(index),
            makeChallenge(id)
        });
    }
    return result;
}

QVariantMap SiapaEngine::makeChallenge(const QString &id) const
{
    static const QHash<QString, QVariantMap> definitions = {
        {"CHOOSE", {
            {"id", "CHOOSE"}, {"title", "ZONA KIRI ATAU KANAN"},
            {"badge", "PILIH SISI"}, {"desc", "Pilih !kiri atau !kanan."},
            {"prompt", "PILIH: !KIRI ATAU !KANAN"}, {"duration", kRoundSeconds},
            {"type", "choice"}
        }},
        {"NUMBER", {
            {"id", "NUMBER"}, {"title", "KODE BRANKAS AMAN"},
            {"badge", "PILIH ANGKA"}, {"desc", "Pilih zona aman dengan !pilih 1-4."},
            {"prompt", "KETIK !PILIH 1-4"}, {"duration", kRoundSeconds},
            {"type", "number"}
        }},
        {"FREEZE", {
            {"id", "FREEZE"}, {"title", "UNDIAN SURVIVOR ARENA"},
            {"badge", "UNDIAN ARENA"}, {"desc", "Survivor ditentukan melalui undian."},
            {"prompt", "SURVIVOR DIUNDI"}, {"duration", kRoundSeconds},
            {"type", "freeze"}
        }},
        {"METEOR", {
            {"id", "METEOR"}, {"title", "HUJAN METEOR"},
            {"badge", "ZONA METEOR"}, {"desc", "Pilih zona aman dengan !pilih 1-4."},
            {"prompt", "KETIK !PILIH 1-4"}, {"duration", kRoundSeconds},
            {"type", "sector"}
        }},
        {"DUEL", {
            {"id", "DUEL"}, {"title", "DUEL ARENA"},
            {"badge", "DUEL 1 LAWAN 1"}, {"desc", "Duel dan survivor ditentukan acak."},
            {"prompt", "DUEL ACAK"}, {"duration", kRoundSeconds},
            {"type", "duel"}
        }},
        {"SURVIVAL", {
            {"id", "SURVIVAL"}, {"title", "BERTAHAN DARI GELOMBANG"},
            {"badge", "GELOMBANG ENERGI"}, {"desc", "Survivor dipilih melalui undian."},
            {"prompt", "BERTAHANLAH"}, {"duration", kRoundSeconds},
            {"type", "survival"}
        }},
        {"FINAL_DUEL", {
            {"id", "FINAL_DUEL"}, {"title", "FINAL DUEL"},
            {"badge", "PENENTUAN JUARA"}, {"desc", "Pilih zona aman dengan !pilih 1-4."},
            {"prompt", "KETIK !PILIH 1-4"}, {"duration", kRoundSeconds},
            {"type", "final"}
        }}
    };

    QVariantMap challenge = definitions.value(id, definitions.value("SURVIVAL"));
    if (id == "NUMBER" || id == "METEOR" || id == "FINAL_DUEL") {
        challenge.insert("choices", makeColorChoices());
    }
    return challenge;
}

QVariantList SiapaEngine::makeColorChoices() const
{
    QVariantList colors = kColors;
    for (qsizetype index = colors.size() - 1; index > 0; --index) {
        const qsizetype swapIndex = randomIndex(static_cast<int>(index + 1));
        colors.swapItemsAt(index, swapIndex);
    }
    QVariantList result;
    for (qsizetype index = 0; index < 4; ++index) {
        QVariantMap color = colors.at(index).toMap();
        color.insert("value", QString::number(index + 1));
        result.push_back(color);
    }
    return result;
}

void SiapaEngine::shuffle(QStringList &values) const
{
    for (qsizetype index = values.size() - 1; index > 0; --index) {
        const qsizetype swapIndex = randomIndex(static_cast<int>(index + 1));
        values.swapItemsAt(index, swapIndex);
    }
}

QString SiapaEngine::normalizedName(const QString &username) const
{
    return username.trimmed().remove(QRegularExpression(QStringLiteral("^@+"))).toLower();
}

} // namespace jule::games
