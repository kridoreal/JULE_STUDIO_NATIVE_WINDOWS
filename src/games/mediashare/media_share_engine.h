#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

struct MediaShareResult
{
    bool success = false;
    QString reason;
    QString message;
    QVariantMap item;
};

class MediaShareEngine final : public QObject
{
    Q_OBJECT

public:
    explicit MediaShareEngine(QString filePath, QObject *parent = nullptr);

    MediaShareResult submit(
        const QString &url,
        const QString &username,
        const QString &message,
        int durationSeconds);
    QVariantMap control(const QString &action);
    bool removeQueuedItem(const QString &id);
    QVariantMap publicState() const;

signals:
    void stateChanged();
    void persistenceError(const QString &message);

private:
    bool load();
    bool save();
    bool publishMutation();
    void finishCurrent(const QString &status);

    QString filePath_;
    QVariantList queue_;
    QVariantList history_;
    QVariantMap current_;
    QString playbackStatus_ = QStringLiteral("idle");
    QString storageError_;
    bool storageLoadFailed_ = false;
};

} // namespace jule::games
