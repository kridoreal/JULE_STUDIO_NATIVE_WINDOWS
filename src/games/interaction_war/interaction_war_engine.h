#pragma once

#include <QObject>
#include <QHash>
#include <QSet>
#include <QVariantMap>

namespace jule::games {

struct InteractionWarOperation
{
    bool success = false;
    QString reason;
    QString message;
    QVariantMap event;
};

class InteractionWarEngine final : public QObject
{
    Q_OBJECT

public:
    explicit InteractionWarEngine(QObject *parent = nullptr);

    InteractionWarOperation processCommand(
        const QString &command,
        const QString &actor,
        const QString &eventId = {});
    QVariantMap publicState() const;

signals:
    void eventOccurred(const QVariantMap &event);

private:
    QHash<QString, int> costs_;
    QSet<QString> seenEvents_;
};

} // namespace jule::games
