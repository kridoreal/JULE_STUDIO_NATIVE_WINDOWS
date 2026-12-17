#pragma once

#include "maze_generator.h"
#include "player_manager.h"

#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace jule::labirin {

enum class GameStatus
{
    Idle,
    Lobby,
    Countdown,
    Playing,
    Finished
};

struct GameOperationResult
{
    bool success = false;
    QString reason;
    QString message;
};

class LabirinGameEngine final : public QObject
{
    Q_OBJECT

public:
    using Clock = std::function<qint64()>;

    explicit LabirinGameEngine(QObject *parent = nullptr);
    explicit LabirinGameEngine(Clock clock, QObject *parent = nullptr);

    GameOperationResult start(
        const QString &initiator = "Streamer",
        int customSize = 21);
    PlayerResult join(
        const QString &username,
        const QString &avatarUrl = {},
        const QString &platform = {},
        const QString &platformUserId = {});
    PlayerResult movePlayer(const QString &username, const QString &direction);
    GameOperationResult stop(const QString &stoppedBy = "Streamer");
    GameOperationResult reset();

    GameStatus status() const;
    bool isActive() const;
    bool isLobby() const;
    bool isPlaying() const;
    const std::optional<Maze> &currentMaze() const;
    const PlayerManager &players() const;
    QVariantMap publicState() const;

signals:
    void eventOccurred(const QString &eventName, const QVariantMap &payload);
    void pointRewardsBatch(const QVariantList &rewards);

private slots:
    void onSecondTick();
    void onCelebrationFinished();

private:
    void startCountdown();
    void startRace();
    void finishPlayer(const Player &player);
    void finishGame();
    void resetInternal();
    void clearTimers();
    void emitEvent(const QString &name, const QVariantMap &payload = {});
    QVariantMap gameResultSummary() const;

    Clock clock_;
    QTimer phaseTimer_;
    QTimer celebrationTimer_;
    GameStatus status_ = GameStatus::Idle;
    std::optional<Maze> maze_;
    PlayerManager playerManager_;
    int lobbyCountdown_ = 60;
    int countdownValue_ = 3;
    qint64 gameStartedAt_ = 0;
    int elapsedSeconds_ = 0;
    QString sessionId_;
    QVariantMap winner_;
};

} // namespace jule::labirin
