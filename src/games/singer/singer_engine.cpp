#include "singer_engine.h"

#include <QDateTime>
#include <QDebug>
#include <QMetaType>
#include <QStringList>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace jule::games {
namespace {

constexpr int kMaximumRecentEventIds = 1000;
constexpr int kMaximumRecentComments = 2000;
constexpr int kMaximumQueuedChatItems = 3;
constexpr int kMaximumGiftCount = 100000;
constexpr qint64 kCommentDedupeWindowMs = 12000;

const QStringList kDefaultBlockedWords = {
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
    blockedWords_ = kDefaultBlockedWords;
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

SingerOperation SingerEngine::configureSettings(const QVariantMap &settings)
{
    const QStringList allowedKeys = {
        "enabled", "eventToggles", "filterBadWords", "badWordsList",
        "minGiftCoins", "maxCommentLength", "likeBatchThreshold",
        "likeCooldownSec"
    };
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!allowedKeys.contains(it.key())) {
            return {false, "invalid_singer_settings", "Pengaturan Singer tidak dikenal."};
        }
    }

    const auto readBoolean = [&settings](
        const QString &key, bool &target) {
        if (!settings.contains(key)) return true;
        const QVariant value = settings.value(key);
        if (value.metaType().id() != QMetaType::Bool) return false;
        target = value.toBool();
        return true;
    };
    bool enabled = enabled_;
    bool filterBadWords = badWordFilterEnabled_;
    bool chatEnabled = chatEnabled_;
    bool giftsEnabled = giftsEnabled_;
    bool followsEnabled = followsEnabled_;
    bool subscribersEnabled = subscribersEnabled_;
    bool sharesEnabled = sharesEnabled_;
    bool likesEnabled = likesEnabled_;
    if (!readBoolean("enabled", enabled) ||
        !readBoolean("filterBadWords", filterBadWords)) {
        return {false, "invalid_singer_settings", "Toggle Singer harus berupa boolean."};
    }
    if (settings.contains("eventToggles")) {
        if (settings.value("eventToggles").metaType().id() != QMetaType::QVariantMap) {
            return {false, "invalid_singer_settings", "eventToggles harus berupa objek."};
        }
        const QVariantMap toggles = settings.value("eventToggles").toMap();
        const QStringList toggleKeys = {
            "chat", "gift", "follow", "subscriber", "share", "like"
        };
        for (auto it = toggles.cbegin(); it != toggles.cend(); ++it) {
            if (!toggleKeys.contains(it.key())) {
                return {false, "invalid_singer_settings", "Jenis event Singer tidak dikenal."};
            }
        }
        const auto readToggle = [&toggles](const QString &key, bool &target) {
            if (!toggles.contains(key)) return true;
            const QVariant value = toggles.value(key);
            if (value.metaType().id() != QMetaType::Bool) return false;
            target = value.toBool();
            return true;
        };
        if (!readToggle("chat", chatEnabled) ||
            !readToggle("gift", giftsEnabled) ||
            !readToggle("follow", followsEnabled) ||
            !readToggle("subscriber", subscribersEnabled) ||
            !readToggle("share", sharesEnabled) ||
            !readToggle("like", likesEnabled)) {
            return {false, "invalid_singer_settings", "Toggle event Singer harus berupa boolean."};
        }
    }

    const auto readInteger = [&settings](
        const QString &key, int current, int minimum, int maximum, int &target) {
        if (!settings.contains(key)) {
            target = current;
            return true;
        }
        bool converted = false;
        const double value = settings.value(key).toDouble(&converted);
        if (!converted || !std::isfinite(value) || std::floor(value) != value ||
            value < minimum || value > maximum) {
            return false;
        }
        target = static_cast<int>(value);
        return true;
    };
    int minimumGiftCoins = 0;
    int maximumCommentLength = 0;
    int likeBatchThreshold = 0;
    int likeCooldownSec = 0;
    if (!readInteger("minGiftCoins", minimumGiftCoins_, 0, 1000000000,
                     minimumGiftCoins) ||
        !readInteger("maxCommentLength", maximumCommentLength_, 1, 500,
                     maximumCommentLength) ||
        !readInteger("likeBatchThreshold", likeBatchThreshold_, 1, 1000000,
                     likeBatchThreshold) ||
        !readInteger("likeCooldownSec", likeCooldownMs_ / 1000, 0, 3600,
                     likeCooldownSec)) {
        return {false, "invalid_singer_settings", "Nilai batas Singer di luar rentang."};
    }

    QStringList blockedWords = blockedWords_;
    if (settings.contains("badWordsList")) {
        const QVariant value = settings.value("badWordsList");
        if (value.metaType().id() != QMetaType::QStringList &&
            value.metaType().id() != QMetaType::QVariantList) {
            return {false, "invalid_singer_settings", "badWordsList harus berupa daftar teks."};
        }
        blockedWords.clear();
        const QVariantList entries = value.toList();
        const QStringList stringEntries = value.toStringList();
        const int count = value.metaType().id() == QMetaType::QStringList
            ? stringEntries.size()
            : entries.size();
        if (count > 100) {
            return {false, "invalid_singer_settings", "Daftar filter Singer terlalu panjang."};
        }
        for (int index = 0; index < count; ++index) {
            const QVariant entry = value.metaType().id() == QMetaType::QStringList
                ? QVariant(stringEntries.at(index))
                : entries.at(index);
            if (entry.metaType().id() != QMetaType::QString) {
                return {false, "invalid_singer_settings", "Kata filter Singer harus berupa teks."};
            }
            const QString word = entry.toString().trimmed().toCaseFolded();
            if (word.isEmpty() || word.size() > 40 ||
                std::any_of(word.cbegin(), word.cend(), [](QChar character) {
                    return character.isNull() ||
                        character.category() == QChar::Other_Control;
                })) {
                return {false, "invalid_singer_settings", "Kata filter Singer tidak valid."};
            }
            if (!blockedWords.contains(word)) blockedWords.push_back(word);
        }
    }

    const bool disabling = enabled_ && !enabled;
    enabled_ = enabled;
    badWordFilterEnabled_ = filterBadWords;
    chatEnabled_ = chatEnabled;
    giftsEnabled_ = giftsEnabled;
    followsEnabled_ = followsEnabled;
    subscribersEnabled_ = subscribersEnabled;
    sharesEnabled_ = sharesEnabled;
    likesEnabled_ = likesEnabled;
    minimumGiftCoins_ = minimumGiftCoins;
    maximumCommentLength_ = maximumCommentLength;
    likeBatchThreshold_ = likeBatchThreshold;
    likeBatchMinimum_ = qMin(15, likeBatchThreshold_);
    likeCooldownMs_ = likeCooldownSec * 1000;
    blockedWords_ = std::move(blockedWords);
    if (disabling) clear();
    else emit stateChanged();
    return {true, {}, "Pengaturan Singer berhasil diterapkan."};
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
    const bool eventEnabled =
        (type == "chat" && chatEnabled_) ||
        (type == "gift" && giftsEnabled_) ||
        (type == "follow" && followsEnabled_ && platform == "tiktok") ||
        (type == "share" && sharesEnabled_) ||
        (type == "member" && subscribersEnabled_ && platform == "youtube") ||
        (type == "like" && likesEnabled_);
    if (!eventEnabled) return;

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
        if (badWordFilterEnabled_) {
            for (const QString &word : blockedWords_) {
                if (foldedComment.contains(word)) return;
            }
        }

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString commentKey = platform + QLatin1Char(':') + userId;
        auto recent = recentComments_.find(commentKey);
        if (recent != recentComments_.end() &&
            recent->first == foldedComment &&
            now - recent->second < kCommentDedupeWindowMs) {
            return;
        }
        recentComments_.insert(commentKey, {foldedComment, now});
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

        QString cleanComment = comment.left(maximumCommentLength_);
        if (comment.size() > maximumCommentLength_) cleanComment += "...";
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
        if (coinsOk && coins < minimumGiftCoins_) return;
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
            ? likeCooldownMs_
            : qMax<qint64>(0, likeCooldownMs_ - (now - lastLikeSpokenAt_));
        if (pendingLikes_ >= likeBatchThreshold_ &&
            (lastLikeSpokenAt_ == 0 || cooldownRemaining == 0)) {
            flushPendingLikes();
        } else if (!likeBatchTimer_.isActive()) {
            likeBatchTimer_.start(static_cast<int>(
                cooldownRemaining > 0 ? cooldownRemaining : likeCooldownMs_));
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
    if (pendingLikes_ < likeBatchMinimum_) return;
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
        {"settings", settings()},
        {"queue", queue_},
        {"current", current_.isEmpty() ? QVariant() : QVariant(current_)},
        {"queueSize", queue_.size()}
    };
}

QVariantMap SingerEngine::settings() const
{
    return {
        {"enabled", enabled_},
        {"eventToggles", QVariantMap{
            {"chat", chatEnabled_},
            {"gift", giftsEnabled_},
            {"follow", followsEnabled_},
            {"subscriber", subscribersEnabled_},
            {"share", sharesEnabled_},
            {"like", likesEnabled_}
        }},
        {"filterBadWords", badWordFilterEnabled_},
        {"badWordsList", blockedWords_},
        {"minGiftCoins", minimumGiftCoins_},
        {"maxCommentLength", maximumCommentLength_},
        {"likeBatchThreshold", likeBatchThreshold_},
        {"likeCooldownSec", likeCooldownMs_ / 1000}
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
