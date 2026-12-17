#pragma once

#include <QObject>
#include <QHash>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace jule::games {

class SiapaHistoryStore;

struct SiapaResult
{
    bool success = false;
    QString message;
};

class SiapaEngine final : public QObject
{
    Q_OBJECT

public:
    explicit SiapaEngine(QObject *parent = nullptr);

    void setHistoryStore(SiapaHistoryStore *historyStore);
    SiapaResult startLobby(const QString &initiator, int lobbySeconds = 60);
    SiapaResult join(
        const QString &username,
        const QString &platform = {},
        const QString &platformUserId = {});
    bool handlePlayerInput(const QString &username, const QString &action);
    SiapaResult stop(const QString &stoppedBy = QStringLiteral("Streamer"));
    SiapaResult reset();

    bool isActive() const;
    bool isLobby() const;
    QString status() const;
    QVariantMap publicState() const;
    QVariantList leaderboard(
        int limit = 10,
        const QString &sortBy = QStringLiteral("total_points")) const;
    QVariantMap playerStats(const QString &username) const;
    bool hasHistoryStore() const;

signals:
    void stateChanged();
    void historyError(const QString &message);
    void pointReward(const QVariantMap &reward);
    void pointRewardsBatch(const QVariantList &rewards);

private slots:
    void tick();

private:
    struct Player
    {
        QString key;
        QString username;
        QString action;
        QString platform;
        QString platformUserId;
        int points = 5;
        int cloudPointsAwarded = 0;
        int rank = 0;
        int survivedRounds = 0;
        bool alive = true;
    };

    struct Round
    {
        int number = 0;
        int targetSurvivors = 1;
        QVariantMap challenge;
    };

    void closeLobby();
    void startPreparing();
    void startRound();
    void finishRound();
    void startCooldown();
    void finishGame();
    void persistResult(bool completed);
    QVariantMap makePointReward(Player &player, const QString &stage);
    void emitPointReward(Player &player, const QString &stage);
    void emitPointRewardsBatch(const QString &stage);
    void clearGame();
    void publish();
    QVector<Round> makeSchedule(int totalPlayers) const;
    QVariantMap makeChallenge(const QString &id) const;
    QVariantMap playerJson(const Player &player) const;
    QVariantList makeColorChoices() const;
    void shuffle(QStringList &values) const;
    QString normalizedName(const QString &username) const;

    QString status_ = QStringLiteral("idle");
    QString sessionId_;
    QString initiator_ = QStringLiteral("Streamer");
    int lobbyCountdown_ = 0;
    int lobbyDuration_ = 60;
    int phaseCountdown_ = 0;
    int phaseDuration_ = 30;
    int currentRoundIndex_ = 0;
    QVector<Player> players_;
    QHash<QString, qsizetype> playerIndices_;
    QStringList alivePlayers_;
    QStringList eliminatedPlayers_;
    QVector<Round> schedule_;
    Round currentRound_;
    QVariantList recentJoined_;
    QVariantList lastEliminated_;
    QVariantMap lastRoundResult_;
    QVariantMap winner_;
    QVariantMap runnerUp_;
    SiapaHistoryStore *historyStore_ = nullptr;
    QVariantList leaderboard_;
    QTimer ticker_;
};

} // namespace jule::games
