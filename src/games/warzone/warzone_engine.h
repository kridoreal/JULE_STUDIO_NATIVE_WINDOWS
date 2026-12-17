#pragma once

#include <QObject>
#include <QTimer>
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
    WarzoneOperation join(const QString &username);
    WarzoneOperation stop(const QString &stoppedBy = "Streamer");
    WarzoneOperation reset();

    bool isActive() const;
    QVariantMap publicState() const;

signals:
    void stateChanged();

private slots:
    void onTick();

private:
    struct Player
    {
        QString username;
        QString callsign;
        QString characterClass;
        QString color;
        bool alive = true;
        int kills = 0;
    };

    void beginBattle();
    void resolvePhase();
    void beginChampion();
    QVariantMap playerJson(const Player &player) const;
    QString status_;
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
