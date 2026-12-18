#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

class InteractionWarStore final
{
public:
    explicit InteractionWarStore(QString filePath);

    QVariantMap settings() const;
    void saveSettings(const QVariantMap &settings);
    bool containsEvent(const QString &eventId) const;
    bool appendEvent(const QVariantMap &event);
    QVariantList history(int limit = 50) const;

private:
    QString filePath_;
};

} // namespace jule::games
