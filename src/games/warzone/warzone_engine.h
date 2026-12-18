#pragma once

#include <QObject>
#include <QTimer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace jule::games {

struct WarzoneOperation
{
    bool success = false;
    QString reason;
    QString message;
};

class WarzoneEngine final : public QObject
{
    Q_OBJECT

public:
    explicit WarzoneEngine(QObject *parent = nullptr);

    WarzoneOperation start(const QString &initiator = "Streamer");
    WarzoneOperation join(
        const QString &username,
        const QString &platform = {},
        const QString &platformUserId = {},
        const QString &eventId = {});
    WarzoneOperation stop(const QString &stoppedBy = "Streamer");
    WarzoneOperation reset();

    bool isActive() const;
    QVariantMap publicState() const;

signals:
    void stateChanged();
    void pointReward(const QVariantMap &reward);

private slots:
    void onTick();

private:
    struct Player
    {
        QString username;
        QString callsign;
        QString characterClass;
        QString color;
        QString platform;
        QString platformUserId;
        QString joinEventId;
        bool alive = true;
        int kills = 0;
    };

    void awardPoints(const Player &player, int amount, const QString &stage);
    void beginBattle();
    void resolvePhase();
    void beginChampion();
    QVariantMap playerJson(const Player &player) const;
    QString status_;
    QString sessionId_;
    QString initiator_;
    QVector<Player> players_;
    QVariantList eliminated_;
    QVariantList killFeed_;
    QVariantMap winner_;
    int phaseNumber_ = 0;
    int countdown_ = 0;
    QTimer timer_;
};

} // namespace jule::games
