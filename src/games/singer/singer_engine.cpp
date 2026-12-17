#include "singer_engine.h"

#include <QDateTime>
#include <QUuid>

namespace jule::games {

SingerEngine::SingerEngine(QObject *parent)
    : QObject(parent)
{
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &SingerEngine::advance);
}

SingerOperation SingerEngine::enqueue(
    const QString &type,
    const QString &user,
    const QString &text,
    int priority)
{
    if (!enabled_) {
        return {false, "singer_disabled", "Singer dinonaktifkan."};
    }
    const QString cleanText = text.trimmed();
    if (cleanText.isEmpty() || cleanText.size() > 500) {
        return {false, "invalid_singer_text", "Teks Singer tidak valid."};
    }
    if (priority < 1 || priority > 4) priority = 2;
    QVariantMap item{
        {"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"type", type.trimmed().isEmpty() ? "chat" : type.trimmed().toLower()},
        {"user", user.trimmed()},
        {"text", cleanText},
        {"priority", priority},
        {"status", "queued"},
        {"createdAt", QDateTime::currentMSecsSinceEpoch()}
    };
    if (queue_.size() >= 30) {
        qsizetype replaceIndex = -1;
        int lowestPriority = -1;
        for (qsizetype index = 0; index < queue_.size(); ++index) {
            const int itemPriority = queue_.at(index).toMap().value("priority").toInt();
            if (itemPriority > lowestPriority) {
                lowestPriority = itemPriority;
                replaceIndex = index;
            }
        }
        if (replaceIndex >= 0 && lowestPriority > priority) {
            queue_.removeAt(replaceIndex);
        } else {
            return {false, "queue_full", "Antrean Singer penuh."};
        }
    }
    qsizetype insertIndex = queue_.size();
    for (qsizetype index = 0; index < queue_.size(); ++index) {
        if (priority < queue_.at(index).toMap().value("priority").toInt()) {
            insertIndex = index;
            break;
        }
    }
    queue_.insert(insertIndex, item);
    if (current_.isEmpty() && !paused_) advance();
    emit stateChanged();
    return {true, {}, "Event Singer masuk antrean."};
}

SingerOperation SingerEngine::clear()
{
    timer_.stop();
    queue_.clear();
    current_.clear();
    emit stateChanged();
    return {true, {}, "Antrean Singer dibersihkan."};
}

SingerOperation SingerEngine::pause()
{
    paused_ = true;
    timer_.stop();
    emit stateChanged();
    return {true, {}, "Singer dijeda."};
}

SingerOperation SingerEngine::resume()
{
    paused_ = false;
    if (current_.isEmpty() && !queue_.isEmpty()) advance();
    emit stateChanged();
    return {true, {}, "Singer dilanjutkan."};
}

QVariantMap SingerEngine::publicState() const
{
    return {
        {"enabled", enabled_},
        {"paused", paused_},
        {"queue", queue_},
        {"current", current_.isEmpty() ? QVariant() : QVariant(current_)},
        {"queueSize", queue_.size()}
    };
}

void SingerEngine::advance()
{
    if (paused_) return;
    if (current_.isEmpty() && !queue_.isEmpty()) {
        current_ = queue_.takeFirst().toMap();
        current_.insert("status", "speaking");
        emit stateChanged();
        timer_.start(1200);
        return;
    }
    if (!current_.isEmpty()) {
        current_.clear();
        emit stateChanged();
        if (!queue_.isEmpty()) timer_.start(400);
    }
}

} // namespace jule::games
