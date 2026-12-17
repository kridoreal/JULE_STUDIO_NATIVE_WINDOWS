#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

class SiapaHistoryStore final
{
public:
    explicit SiapaHistoryStore(QString filePath);

    bool recordGameResult(
        const QString &sessionId,
        const QVariantList &players,
        int totalRounds,
        bool completed);
    QVariantList leaderboard(int limit = 10) const;

private:
    QString filePath_;
};

} // namespace jule::games
