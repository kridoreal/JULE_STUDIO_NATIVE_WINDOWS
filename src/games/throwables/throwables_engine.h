#pragma once

#include <QObject>
#include <QHash>
#include <QTimer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace jule::games {

struct ThrowablesResult
{
    bool success = false;
    int statusCode = 400;
    QString reason;
    QVariantMap value;
};

class ThrowablesEngine final : public QObject
{
    Q_OBJECT

public:
    explicit ThrowablesEngine(QString filePath, QObject *parent = nullptr);

    QVariantMap publicState() const;
    QVariantList listItems(bool enabledOnly = false) const;
    QVariantList historyEntries(int limit = 50, const QString &platform = {},
                                const QString &itemId = {}, const QString &search = {},
                                bool includeTests = true) const;
    QVariantMap historyStats() const;
    QVariantMap customPositions() const;
    QVariantList activePlayers(int limit = 150) const;
    QVariantMap platformSnapshot() const;
    QVariantMap settings() const;
    QString storageError() const;

    ThrowablesResult createItem(const QVariantMap &input);
    ThrowablesResult updateItem(const QString &id, const QVariantMap &input);
    ThrowablesResult deleteItem(const QString &id);
    ThrowablesResult resetItems();
    ThrowablesResult saveSettings(const QVariantMap &patch);
    ThrowablesResult triggerTestThrow(const QVariantMap &input);
    ThrowablesResult reservePaidThrow(
        const QVariantMap &sender,
        const QVariantMap &target,
        const QString &itemId,
        const QString &eventId);
    ThrowablesResult completePaidThrow(
        const QString &reservationId,
        qint64 senderBalanceAfter);
    void cancelPaidThrow(const QString &reservationId);
    ThrowablesResult savePlayerPosition(const QVariantMap &input);
    ThrowablesResult removePlayerPosition(const QVariantMap &input);
    QVariantMap observePlayer(const QString &platform, const QString &platformUserId,
                              const QString &username, const QString &displayName,
                              const QString &sourceEvent);
    QVariantMap resolveActivePlayer(const QString &rawTarget,
                                    const QString &senderPlatform,
                                    const QString &senderPlatformUserId) const;

signals:
    void stateChanged();
    void settingsChanged(const QVariantMap &settings);
    void eventDispatched(const QVariantMap &event);
    void persistenceError(const QString &message);

private:
    QVariantMap queueStatus() const;
    bool enqueueEvent(const QVariantMap &event, int priority, QString &reason);
    void releasePaidThrowReservation(const QString &reservationId);
    void pumpQueue();
    void completeEvent(const QString &eventId);
    QVariantMap resolvePlayerCoordinates(
        const QString &platform, const QString &platformUserId,
        const QString &aspect, int preferredOffset) const;
    QVariantMap resolveThrowPair(
        const QString &senderPlatform, const QString &senderId,
        const QString &targetPlatform, const QString &targetId) const;
    bool load();
    bool save();
    QVariantMap validateItem(const QVariantMap &input, const QVariantMap *existing,
                             QString &reason) const;
    bool persistMutation();

    QString filePath_;
    QVariantList items_;
    QVariantList history_;
    QVariantMap positions_;
    QHash<QString, QVariantMap> activePlayers_;
    QVariantMap settings_;
    QVector<QVariantMap> queue_;
    QHash<QString, QVariantMap> pendingPaidThrows_;
    QHash<QString, QString> pendingPaidThrowCooldowns_;
    QHash<QString, QString> pendingPaidThrowUsers_;
    QHash<QString, QString> pendingPaidThrowEvents_;
    QHash<QString, qint64> itemCooldowns_;
    QHash<QString, qint64> userCooldowns_;
    QHash<QString, QVariantMap> activeEvents_;
    QHash<QString, QTimer *> activeTimers_;
    QString storageError_;
    qint64 tiktokLastEventAt_ = 0;
    qint64 youtubeLastEventAt_ = 0;
    quint64 processedCount_ = 0;
    quint64 droppedCount_ = 0;
};

} // namespace jule::games
