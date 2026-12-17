#pragma once

#include <QObject>
#include <QHash>
#include <QPair>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

struct SingerOperation
{
    bool success = false;
    QString reason;
    QString message;
};

class SingerEngine final : public QObject
{
    Q_OBJECT

public:
    explicit SingerEngine(QObject *parent = nullptr);

    SingerOperation enqueue(
        const QString &type,
        const QString &user,
        const QString &text,
        int priority = 2);
    SingerOperation clear();
    SingerOperation skipCurrent();
    SingerOperation pause();
    SingerOperation resume();
    QVariantMap publicState() const;
    void completeCurrent();
    void handleLiveEvent(const QString &type, const QVariantMap &payload);

signals:
    void stateChanged();
    void speechRequested(const QString &text, const QString &itemId);

private slots:
    void advance();
    void flushPendingLikes();

private:
    bool rememberEvent(const QString &platform, const QString &type, const QString &eventId);

    QVariantList queue_;
    QVariantMap current_;
    QTimer timer_;
    QTimer likeBatchTimer_;
    QSet<QString> recentEventIds_;
    QQueue<QString> recentEventOrder_;
    QHash<QString, QPair<QString, qint64>> recentComments_;
    int pendingLikes_ = 0;
    qint64 lastLikeSpokenAt_ = 0;
    bool enabled_ = true;
    bool paused_ = false;
};

} // namespace jule::games
