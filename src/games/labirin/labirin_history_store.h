#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

namespace jule::labirin {

class LabirinHistoryStore final
{
public:
    explicit LabirinHistoryStore(QString filePath);

    bool recordGameResult(const QVariantMap &summary);
    QVariantList leaderboard(int limit = 10) const;
    std::optional<QVariantMap> playerStats(const QString &username) const;

private:
    QString filePath_;
};

} // namespace jule::labirin
