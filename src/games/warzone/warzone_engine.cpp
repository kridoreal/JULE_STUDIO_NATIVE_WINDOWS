#include "warzone_engine.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>

namespace jule::games {
namespace {

struct CharacterClass
{
    const char *name;
    const char *color;
};

const CharacterClass kClasses[] = {
    {"COMMANDO", "#ef4444"}, {"SNIPER", "#38bdf8"},
    {"ASSASSIN", "#a78bfa"}, {"MEDIC", "#34d399"},
    {"DEMOLITION", "#fb923c"}, {"SHADOW", "#c084fc"},
    {"RANGER", "#a3e635"}, {"GHOST", "#cbd5e1"},
    {"TACTICAL ELITE", "#facc15"}, {"WAR MACHINE", "#fb7185"}
};

QString normalized(const QString &username)
{
    return username.trimmed().remove(QRegularExpression("^@+"));
}

} // namespace

WarzoneEngine::WarzoneEngine(QObject *parent)
    : QObject(parent),
      status_("idle")
{
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, &WarzoneEngine::onTick);
}

WarzoneOperation WarzoneEngine::start(const QString &initiator)
{
    if (isActive()) {
        return {false, "warzone_already_active", "Warzone sedang berlangsung."};
    }
    reset();
    initiator_ = initiator.trimmed().isEmpty() ? "Streamer" : initiator.trimmed();
    sessionId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    status_ = "lobby";
    countdown_ = 60;
    timer_.start();
    emit stateChanged();
    return {true, {}, "JULE WARZONE dibuka. Ketik !join untuk mendaftar."};
}

WarzoneOperation WarzoneEngine::join(
    const QString &username,
    const QString &platform,
    const QString &platformUserId,
    const QString &eventId)
{
    if (status_ != "lobby") {
        return {false, "lobby_closed", "Pendaftaran Warzone sudah ditutup."};
    }
    const QString name = normalized(username);
    if (name.isEmpty()) {
        return {false, "invalid_username", "Username tidak valid."};
    }
    for (const Player &player : players_) {
        if (player.username.compare(name, Qt::CaseInsensitive) == 0) {
            return {false, "already_joined", "Kamu sudah terdaftar."};
        }
    }
    if (players_.size() >= 1000) {
        return {false, "arena_full", "Kapasitas Warzone penuh."};
    }
    const int index = players_.size();
    const auto &character = kClasses[index % 10];
    const QString callsignPrefix =
        QString::fromLatin1(character.name);
    QString prefix;
    for (const QChar ch : callsignPrefix) {
        if (ch.isLetter()) prefix.push_back(ch);
    }
    prefix = prefix.left(4);
    players_.push_back({
        name,
        QString("%1-%2").arg(prefix)
            .arg(index + 1, 3, 10, QLatin1Char('0')),
        QString::fromLatin1(character.name),
        QString::fromLatin1(character.color),
        platform.trimmed().toLower(),
        platformUserId.trimmed(),
        eventId.trimmed(),
        true,
        0
    });
    awardPoints(players_.last(), 10, QStringLiteral("join"));
    emit stateChanged();
    return {true, {}, QString("%1 bergabung ke Warzone.").arg(name)};
}

WarzoneOperation WarzoneEngine::stop(const QString &stoppedBy)
{
    Q_UNUSED(stoppedBy);
    if (!isActive()) {
        return {false, "warzone_not_active", "Tidak ada Warzone yang berjalan."};
    }
    timer_.stop();
    status_ = "idle";
    emit stateChanged();
    return {true, {}, "Warzone dihentikan."};
}

WarzoneOperation WarzoneEngine::reset()
{
    timer_.stop();
    status_ = "idle";
    initiator_.clear();
    sessionId_.clear();
    players_.clear();
    eliminated_.clear();
    killFeed_.clear();
    winner_.clear();
    phaseNumber_ = 0;
    countdown_ = 0;
    emit stateChanged();
    return {true, {}, "Warzone di-reset."};
}

bool WarzoneEngine::isActive() const
{
    return status_ != "idle";
}

QVariantMap WarzoneEngine::publicState() const
{
    QVariantList alive;
    QVariantList all;
    for (const Player &player : players_) {
        const QVariantMap json = playerJson(player);
        all.push_back(json);
        if (player.alive) alive.push_back(json);
    }
    return {
        {"game", "warzone"},
        {"status", status_},
        {"initiator", initiator_},
        {"countdown", countdown_},
        {"phase", phaseNumber_},
        {"players", all},
        {"alive", alive},
        {"eliminated", eliminated_},
        {"killFeed", killFeed_},
        {"winner", winner_.isEmpty() ? QVariant() : QVariant(winner_)}
    };
}

void WarzoneEngine::onTick()
{
    if (status_ == "lobby") {
        --countdown_;
        if (countdown_ <= 0) {
            if (players_.size() < 2) {
                status_ = "cancelled";
                timer_.stop();
            } else {
                status_ = "deploying";
                countdown_ = 4;
            }
        }
    } else if (status_ == "deploying") {
        --countdown_;
        if (countdown_ <= 0) beginBattle();
    } else if (status_ == "battle") {
        --countdown_;
        if (countdown_ <= 0) resolvePhase();
    } else if (status_ == "resolving") {
        --countdown_;
        if (countdown_ <= 0) {
            int aliveCount = 0;
            for (const Player &player : players_) aliveCount += player.alive;
            if (aliveCount <= 1) beginChampion();
            else beginBattle();
        }
    } else if (status_ == "champion_countdown") {
        --countdown_;
        if (countdown_ <= 0) {
            status_ = "champion";
            timer_.stop();
            for (const Player &player : players_) {
                if (player.alive) {
                    awardPoints(player, 500, QStringLiteral("champion"));
                    break;
                }
            }
        }
    }
    emit stateChanged();
}

void WarzoneEngine::awardPoints(
    const Player &player,
    int amount,
    const QString &stage)
{
    if (player.platformUserId.isEmpty() ||
        (player.platform != QStringLiteral("youtube") &&
         player.platform != QStringLiteral("tiktok") &&
         player.platform != QStringLiteral("simulasi"))) {
        return;
    }
    const QByteArray idempotencyMaterial = QStringList{
        sessionId_, stage, player.platform, player.platformUserId
    }.join(QLatin1Char('\n')).toUtf8();
    const QString idempotencyKey =
        QStringLiteral("native:warzone:%1").arg(QString::fromLatin1(
            QCryptographicHash::hash(
                idempotencyMaterial, QCryptographicHash::Sha256).toHex()));
    emit pointReward({
        {"identity", QVariantMap{
            {"platform", player.platform},
            {"platformUserId", player.platformUserId},
            {"username", player.username.toLower()
                .replace(QRegularExpression("\\s+"), "_")},
            {"displayName", player.username}
        }},
        {"amount", amount},
        {"source", "warzone"},
        {"description", stage == QStringLiteral("join")
            ? QStringLiteral("Bergabung ke Jule Warzone")
            : QStringLiteral("Juara Jule Warzone")},
        {"eventId", idempotencyKey},
        {"idempotencyKey", idempotencyKey},
        {"providerEventId", player.joinEventId}
    });
}

void WarzoneEngine::beginBattle()
{
    status_ = "battle";
    ++phaseNumber_;
    countdown_ = 12;
}

void WarzoneEngine::resolvePhase()
{
    QVector<int> aliveIndices;
    for (int index = 0; index < players_.size(); ++index) {
        if (players_[index].alive) aliveIndices.push_back(index);
    }
    if (aliveIndices.size() <= 1) {
        beginChampion();
        return;
    }
    std::shuffle(aliveIndices.begin(), aliveIndices.end(),
                 *QRandomGenerator::global());
    int casualties = std::max(1, static_cast<int>(aliveIndices.size() * 0.2));
    casualties = std::min(casualties, static_cast<int>(aliveIndices.size()) - 1);
    for (int index = 0; index < casualties; ++index) {
        Player &eliminated = players_[aliveIndices[index]];
        eliminated.alive = false;
        const QVariantMap event = {
            {"username", eliminated.username},
            {"callsign", eliminated.callsign},
            {"phase", phaseNumber_},
            {"timestamp", QDateTime::currentMSecsSinceEpoch()}
        };
        eliminated_.push_back(event);
        killFeed_.push_front(event);
    }
    while (killFeed_.size() > 20) killFeed_.removeLast();
    status_ = "resolving";
    countdown_ = 4;
}

void WarzoneEngine::beginChampion()
{
    status_ = "champion_countdown";
    countdown_ = 3;
    winner_.clear();
    for (const Player &player : players_) {
        if (player.alive) {
            winner_ = playerJson(player);
            break;
        }
    }
}

QVariantMap WarzoneEngine::playerJson(const Player &player) const
{
    return {
        {"username", player.username},
        {"callsign", player.callsign},
        {"characterClass", player.characterClass},
        {"color", player.color},
        {"alive", player.alive},
        {"kills", player.kills}
    };
}

} // namespace jule::games
