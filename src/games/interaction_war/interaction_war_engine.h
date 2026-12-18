#pragma once

#include <QObject>
#include <QHash>
#include <QQueue>
#include <QSet>
#include <QVariantMap>

namespace jule::games {

class InteractionWarStore;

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

    void setStore(InteractionWarStore *store);
    InteractionWarOperation configureSettings(const QVariantMap &settings);
    InteractionWarOperation prepareCommand(
        const QString &command,
        const QString &actor,
        const QString &platform,
        const QString &platformUserId,
        const QString &eventId = {}) const;
    InteractionWarOperation commitPreparedCommand(const QVariantMap &event);
    bool isInteractionWarCommand(const QString &command) const;
    InteractionWarOperation processCommand(
        const QString &command,
        const QString &actor,
        const QString &eventId = {});
    QVariantMap publicState() const;
    QVariantList history(int limit = 50) const;

signals:
    void eventOccurred(const QVariantMap &event);
    void storageError(const QString &message);

private:
    QVariantMap settings_;
    QHash<QString, int> costs_;
    QSet<QString> seenEvents_;
    QQueue<QString> seenEventOrder_;
    InteractionWarStore *store_ = nullptr;
    bool overlayEnabled_ = true;
};

} // namespace jule::games
