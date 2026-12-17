#pragma once

#include <QObject>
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

signals:
    void stateChanged();
    void speechRequested(const QString &text, const QString &itemId);

private slots:
    void advance();

private:
    QVariantList queue_;
    QVariantMap current_;
    QTimer timer_;
    bool enabled_ = true;
    bool paused_ = false;
};

} // namespace jule::games
