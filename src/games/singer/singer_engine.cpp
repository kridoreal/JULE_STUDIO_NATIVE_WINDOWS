#include "singer_engine.h"

#include <QDateTime>
#include <QDebug>
#include <QStringList>
#include <QUuid>

namespace jule::games {
namespace {

constexpr int kMaximumRecentEventIds = 1000;
constexpr int kMaximumRecentComments = 2000;
constexpr int kMaximumCommentLength = 60;
constexpr int kMaximumQueuedChatItems = 3;
constexpr int kMaximumGiftCount = 100000;
constexpr int kLikeBatchThreshold = 50;
constexpr int kLikeBatchMinimum = 15;
constexpr qint64 kCommentDedupeWindowMs = 12000;
constexpr qint64 kLikeCooldownMs = 12000;

const QStringList kBlockedWords = {
    "anjing", "babi", "kontol", "memek", "bangsat", "goblok", "tolol",
    "kampret", "slot", "judol", "gacor", "zeus", "pragmatic", "open bo",
    "vcs"
};

QString cleanAuthorName(const QVariantMap &payload)
{
    QString author = payload.value("authorName").toString().trimmed();
    if (author.isEmpty()) author = "Viewer";
    return author.left(80);
}

} // namespace

SingerEngine::SingerEngine(QObject *parent)
    : QObject(parent)
{
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &SingerEngine::advance);
    likeBatchTimer_.setSingleShot(true);
    connect(&likeBatchTimer_, &QTimer::timeout,
            this, &SingerEngine::flushPendingLikes);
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
    if (current_.isEmpty() && !paused_ && !timer_.isActive()) advance();
    emit stateChanged();
    return {true, {}, "Event Singer masuk antrean."};
}

SingerOperation SingerEngine::clear()
{
    timer_.stop();
    likeBatchTimer_.stop();
    pendingLikes_ = 0;
    queue_.clear();
    current_.clear();
    emit stateChanged();
    return {true, {}, "Antrean Singer dibersihkan."};
}

SingerOperation SingerEngine::skipCurrent()
{
    if (current_.isEmpty()) {
        return {false, "singer_nothing_playing", "Tidak ada suara Singer yang sedang diputar."};
    }
    timer_.stop();
    current_.clear();
    emit stateChanged();
    if (!paused_ && !queue_.isEmpty()) advance();
    return {true, {}, "Suara Singer dilewati."};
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

void SingerEngine::completeCurrent()
{
    if (current_.isEmpty()) return;
    current_.clear();
    emit stateChanged();
    if (!paused_ && !queue_.isEmpty()) timer_.start(400);
}

void SingerEngine::handleLiveEvent(
    const QString &type,
    const QVariantMap &payload)
{
    if (!enabled_ || payload.value("isHistorical").toBool() ||
        type == "join") {
        return;
    }

    const QString platform = payload.value("platform").toString().trimmed().toLower();
    if (platform != "tiktok" && platform != "youtube") return;
    const QString eventId = payload.value("eventId").toString().trimmed();
    if (!eventId.isEmpty() && !rememberEvent(platform, type, eventId)) return;

    const QString author = cleanAuthorName(payload);
    const QString userId =
        payload.value("platformUserId").toString().trimmed().isEmpty()
        ? author
        : payload.value("platformUserId").toString().trimmed();

    if (type == "chat") {
        const QString comment = payload.value("message").toString().trimmed();
        if (comment.isEmpty()) return;
        const QString foldedComment = comment.toCaseFolded();
        for (const QString &word : kBlockedWords) {
            if (foldedComment.contains(word)) return;
        }

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto recent = recentComments_.find(userId);
        if (recent != recentComments_.end() &&
            recent->first == foldedComment &&
            now - recent->second < kCommentDedupeWindowMs) {
            return;
        }
        recentComments_.insert(userId, {foldedComment, now});
        if (recentComments_.size() > kMaximumRecentComments) {
            for (auto it = recentComments_.begin();
                 it != recentComments_.end();) {
                if (now - it->second >= kCommentDedupeWindowMs) {
                    it = recentComments_.erase(it);
                } else {
                    ++it;
                }
            }
            if (recentComments_.size() > kMaximumRecentComments) {
                recentComments_.erase(recentComments_.begin());
            }
        }

        QString cleanComment = comment.left(kMaximumCommentLength);
        if (comment.size() > kMaximumCommentLength) cleanComment += "...";
        int queuedChatCount = 0;
        qsizetype oldestChatIndex = -1;
        for (qsizetype index = 0; index < queue_.size(); ++index) {
            if (queue_.at(index).toMap().value("type").toString() != "chat") {
                continue;
            }
            if (oldestChatIndex < 0) oldestChatIndex = index;
            ++queuedChatCount;
        }
        if (queuedChatCount >= kMaximumQueuedChatItems &&
            oldestChatIndex >= 0) {
            queue_.removeAt(oldestChatIndex);
            qWarning().noquote()
                << "Singer chat queue full; replacing the oldest pending chat.";
        }
        enqueue("chat", author,
                QString("%1 berkomentar: %2").arg(author, cleanComment), 3);
        return;
    }

    if (type == "gift") {
        const QString giftName =
            payload.value("giftName").toString().trimmed().isEmpty()
            ? QStringLiteral("Gift")
            : payload.value("giftName").toString().trimmed().left(80);
        bool repeatCountOk = false;
        const int requestedRepeatCount =
            payload.value("repeatCount").toInt(&repeatCountOk);
        const int repeatCount = qBound(
            1, repeatCountOk ? requestedRepeatCount : 1, kMaximumGiftCount);
        bool coinsOk = false;
        const double coins = payload.value("coinValue").toDouble(&coinsOk);
        const int priority = coinsOk && coins >= 100.0 ? 1 : 2;
        enqueue("gift", author,
                QString("Terima kasih, %1, atas %2 %3!")
                    .arg(author)
                    .arg(repeatCount)
                    .arg(giftName),
                priority);
        return;
    }

    if (type == "follow" && platform == "tiktok") {
        enqueue("follow", author,
                QString("Terima kasih kepada %1 yang sudah mengikuti!").arg(author),
                3);
        return;
    }

    if (type == "share") {
        enqueue("share", author,
                QString("Terima kasih, %1, sudah membagikan LIVE ini!").arg(author),
                2);
        return;
    }

    if (type == "member" && platform == "youtube") {
        QString tier = payload.value("tier").toString().trimmed();
        if (tier.isEmpty()) tier = "Membership";
        enqueue("subscriber", author,
                QString("Selamat datang, %1, sebagai subscriber baru YouTube (%2)!")
                    .arg(author, tier.left(80)),
                3);
        return;
    }

    if (type == "like") {
        bool countOk = false;
        const int requestedCount = payload.value("count").toInt(&countOk);
        const int count = qBound(
            1, countOk ? requestedCount : 1, 1000000);
        pendingLikes_ = qMin(pendingLikes_ + count, 1000000);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const qint64 cooldownRemaining = lastLikeSpokenAt_ == 0
            ? kLikeCooldownMs
            : qMax<qint64>(0, kLikeCooldownMs - (now - lastLikeSpokenAt_));
        if (pendingLikes_ >= kLikeBatchThreshold &&
            (lastLikeSpokenAt_ == 0 || cooldownRemaining == 0)) {
            flushPendingLikes();
        } else if (!likeBatchTimer_.isActive()) {
            likeBatchTimer_.start(static_cast<int>(
                cooldownRemaining > 0 ? cooldownRemaining : kLikeCooldownMs));
        }
    }
}

bool SingerEngine::rememberEvent(
    const QString &platform,
    const QString &type,
    const QString &eventId)
{
    const QString key = platform + ":" + type + ":" + eventId;
    if (recentEventIds_.contains(key)) return false;
    recentEventIds_.insert(key);
    recentEventOrder_.enqueue(key);
    while (recentEventOrder_.size() > kMaximumRecentEventIds) {
        recentEventIds_.remove(recentEventOrder_.dequeue());
    }
    return true;
}

void SingerEngine::flushPendingLikes()
{
    likeBatchTimer_.stop();
    if (pendingLikes_ < kLikeBatchMinimum) return;
    const int count = pendingLikes_;
    pendingLikes_ = 0;
    lastLikeSpokenAt_ = QDateTime::currentMSecsSinceEpoch();
    enqueue("like", "Penonton",
            QString("Terima kasih atas %1 like dukungannya!").arg(count), 4);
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
    if (paused_ || !current_.isEmpty() || queue_.isEmpty()) return;
    current_ = queue_.takeFirst().toMap();
    current_.insert("status", "speaking");
    emit stateChanged();
    emit speechRequested(
        current_.value("text").toString(),
        current_.value("id").toString());
}

} // namespace jule::games
