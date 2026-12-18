#include "games/throwables/throwables_engine.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace jule::games {
namespace {

constexpr qint64 kMaximumStoreBytes = 1024 * 1024;
constexpr qsizetype kMaximumHistoryEntries = 2000;
constexpr int kMaximumHistoryPageSize = 200;
constexpr int kMaximumCustomPositions = 500;
constexpr int kMaximumActivePlayers = 500;
constexpr int kMaximumItemCooldowns = 5000;

struct PositionSlot
{
    int xPct;
    int yPct;
    const char *anchor;
};

const QVector<PositionSlot> kLandscapeSlots = {
    {16, 26, "top-left"}, {84, 26, "top-right"},
    {16, 74, "bottom-left"}, {84, 74, "bottom-right"},
    {30, 20, "upper-left"}, {70, 20, "upper-right"},
    {28, 80, "lower-left"}, {72, 80, "lower-right"},
    {12, 50, "mid-left"}, {88, 50, "mid-right"},
    {48, 18, "top-center"}, {52, 82, "bottom-center"}
};
const QVector<PositionSlot> kPortraitSlots = {
    {22, 24, "top-left"}, {78, 24, "top-right"},
    {22, 72, "bottom-left"}, {78, 72, "bottom-right"},
    {24, 44, "mid-left"}, {76, 44, "mid-right"},
    {50, 20, "top-center"}, {50, 78, "bottom-center"},
    {26, 58, "lower-left"}, {74, 58, "lower-right"}
};
const QStringList kThrowAnimations = {
    "arc", "arc-heavy", "spin-fast", "lob-soft", "fast-line",
    "wobble", "flop-spin", "float-grace", "sky-strike"
};
const QStringList kImpactAnimations = {
    "explosion", "slap-shake", "splat-red", "egg-crack", "cream-stick",
    "rock-smash", "stink-splat", "fish-slap", "petal-shower",
    "lightning-bolt", "splat"
};
const QStringList kSoundEffects = {
    "explosion", "slap", "splat", "crack", "cream",
    "thud", "squish", "wet-slap", "sparkle", "thunder"
};

QVariantMap defaultSettings()
{
    return {
        {"enabled", true},
        {"overlayEnabled", true},
        {"showInMainOverlay", true},
        {"layoutMode", "auto"},
        {"overlayPosition", "full"},
        {"overlayScale", 1.0},
        {"volume", 0.8},
        {"muted", false},
        {"maxQueueSize", 50},
        {"maxConcurrent", 4},
        {"userRateLimitMs", 1500},
        {"showSenderBadge", true},
        {"showTargetBadge", true},
        {"allowSamePlatformWithoutPrefix", true}
    };
}

QVariantMap defaultItem(const QString &id, const QString &name, const QString &icon,
                        int price, const QString &throwAnimation,
                        const QString &impactAnimation, const QString &soundEffect,
                        int duration, int cooldown, int order, const QString &description)
{
    return {
        {"id", id}, {"name", name}, {"icon", icon}, {"price", price},
        {"throwAnimation", throwAnimation}, {"impactAnimation", impactAnimation},
        {"soundEffect", soundEffect}, {"durationMs", duration},
        {"cooldownMs", cooldown}, {"enabled", true}, {"sortOrder", order},
        {"isDefault", true}, {"description", description}
    };
}

QString slugifyId(QString raw)
{
    raw = raw.trimmed().toLower();
    raw.replace(QRegularExpression("[^a-z0-9_-]+"), "-");
    while (raw.startsWith('-')) raw.remove(0, 1);
    while (raw.endsWith('-')) raw.chop(1);
    return raw.left(32);
}

QString normalizedPlatform(QString raw)
{
    raw = raw.trimmed().toLower();
    if (raw == "tt") return "tiktok";
    if (raw == "yt") return "youtube";
    return QStringList{"tiktok", "youtube", "simulasi"}.contains(raw)
        ? raw : QString();
}

QString playerKey(const QString &platform, const QString &userId)
{
    return platform + QLatin1Char(':') + userId.trimmed().toLower();
}

double clampPositionPct(const QVariant &value, double fallback)
{
    bool ok = false;
    double number = value.toDouble(&ok);
    if (!ok || !std::isfinite(number)) number = fallback;
    return std::clamp(std::round(number * 10.0) / 10.0, 8.0, 92.0);
}

quint64 positionHash(const QString &key)
{
    quint32 hash = 2166136261u;
    for (const QChar character : key) {
        hash ^= character.unicode();
        hash *= 16777619u;
    }
    const qint64 signedHash = hash >= 0x80000000u
        ? static_cast<qint64>(hash) - 0x100000000LL
        : static_cast<qint64>(hash);
    return static_cast<quint64>(signedHash < 0 ? -signedHash : signedHash);
}

bool validPositionCoordinates(const QVariantMap &position)
{
    bool xOk = false;
    bool yOk = false;
    const double x = position.value("xPct").toDouble(&xOk);
    const double y = position.value("yPct").toDouble(&yOk);
    return xOk && yOk && std::isfinite(x) && std::isfinite(y) &&
        x >= 8.0 && x <= 92.0 && y >= 8.0 && y <= 92.0;
}

QVariantList defaultItems()
{
    return {
        defaultItem("bom", "Bom", "💣", 200, "arc-heavy", "explosion", "explosion",
                    2400, 12000, 1, "Ledakan dahsyat dengan gelombang kejut pada target."),
        defaultItem("sandal", "Sandal", "🩴", 50, "spin-fast", "slap-shake", "slap",
                    1800, 5000, 2, "Sandal legendaris terbang berputar mengenai target."),
        defaultItem("tomat", "Tomat", "🍅", 60, "arc", "splat-red", "splat",
                    1900, 5000, 3, "Tomat matang pecah berceceran di target."),
        defaultItem("telur", "Telur", "🥚", 75, "arc", "egg-crack", "crack",
                    2000, 6000, 4, "Telur mentah pecah tepat di wajah target."),
        defaultItem("kue", "Kue", "🎂", 120, "lob-soft", "cream-stick", "cream",
                    2300, 8000, 5, "Kue tart menempel penuh krim di wajah target."),
        defaultItem("batu", "Batu", "🧱", 100, "fast-line", "rock-smash", "thud",
                    1700, 7000, 6, "Batu bata terlempar cepat dengan benturan keras."),
        defaultItem("kotoran", "Kotoran", "💩", 90, "wobble", "stink-splat", "squish",
                    2200, 8000, 7, "Lemparan komedi dengan efek awan bau dan kilau lalat."),
        defaultItem("ikan", "Ikan", "🐟", 80, "flop-spin", "fish-slap", "wet-slap",
                    1900, 6000, 8, "Ikan segar terbang menampar target dengan cipratan air."),
        defaultItem("mawar", "Mawar", "🌹", 40, "float-grace", "petal-shower", "sparkle",
                    2500, 4000, 9, "Hadiah mawar romantis dengan hujan kelopak merah."),
        defaultItem("petir", "Petir", "⚡", 300, "sky-strike", "lightning-bolt", "thunder",
                    2200, 15000, 10, "Sambaran petir menyala dari langit menghantam target.")
    };
}

bool safeInteger(const QVariant &value, int minimum, int maximum, int &result)
{
    bool ok = false;
    const double parsed = value.toDouble(&ok);
    if (!ok || !std::isfinite(parsed) || std::floor(parsed) != parsed ||
        parsed < minimum || parsed > maximum) {
        return false;
    }
    result = static_cast<int>(parsed);
    return true;
}

bool validateHistoryRow(const QVariantMap &row, QString &reason)
{
    const QStringList requiredTextFields = {
        "id", "senderPlatform", "senderPlatformUserId", "senderUsername",
        "senderDisplayName", "targetPlatform", "targetPlatformUserId",
        "targetUsername", "targetDisplayName", "itemId", "itemName",
        "status", "createdAt"
    };
    for (const QString &field : requiredTextFields) {
        if (row.value(field).toString().trimmed().isEmpty()) {
            reason = QStringLiteral("invalid_history_%1").arg(field);
            return false;
        }
    }
    const QStringList platforms = {"tiktok", "youtube", "simulasi"};
    if (!platforms.contains(row.value("senderPlatform").toString()) ||
        !platforms.contains(row.value("targetPlatform").toString())) {
        reason = "invalid_history_platform";
        return false;
    }
    if (row.value("isTest").metaType().id() != QMetaType::Bool) {
        reason = "invalid_history_isTest";
        return false;
    }
    int pointsSpent = 0;
    if (!safeInteger(row.value("pointsSpent"), 0, 1000000, pointsSpent)) {
        reason = "invalid_history_pointsSpent";
        return false;
    }
    return true;
}

} // namespace

ThrowablesEngine::ThrowablesEngine(QString filePath, QObject *parent)
    : QObject(parent), filePath_(std::move(filePath)),
      items_(defaultItems()), settings_(defaultSettings())
{
    load();
}

QVariantMap ThrowablesEngine::publicState() const
{
    return {
        {"success", true},
        {"settings", settings_},
        {"items", listItems()},
        {"queue", queueStatus()},
        {"storageAvailable", storageError_.isEmpty()},
        {"storageError", storageError_},
        {"stats", historyStats()},
        {"activePlayers", activePlayers()},
        {"platforms", platformSnapshot()},
        {"customPositions", positions_},
        {"recentDispatches", QVariantList{}},
        {"options", QVariantMap{
            {"throwAnimations", kThrowAnimations},
            {"impactAnimations", kImpactAnimations},
            {"soundEffects", kSoundEffects}
        }}
    };
}

QVariantList ThrowablesEngine::listItems(bool enabledOnly) const
{
    QVariantList result;
    for (const QVariant &entry : items_) {
        const QVariantMap item = entry.toMap();
        if (!enabledOnly || item.value("enabled").toBool()) {
            result.push_back(item);
        }
    }
    std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        const QVariantMap a = left.toMap();
        const QVariantMap b = right.toMap();
        const int orderA = a.value("sortOrder").toInt();
        const int orderB = b.value("sortOrder").toInt();
        return orderA == orderB
            ? a.value("id").toString() < b.value("id").toString()
            : orderA < orderB;
    });
    return result;
}

QVariantList ThrowablesEngine::historyEntries(
    int limit, const QString &platform, const QString &itemId,
    const QString &search, bool includeTests) const
{
    const int safeLimit = std::clamp(limit, 1, kMaximumHistoryPageSize);
    const QString cleanPlatform = platform.trimmed().toLower();
    const QString cleanItemId = slugifyId(itemId);
    if (!itemId.trimmed().isEmpty() && cleanItemId.isEmpty()) return {};
    const QString cleanSearch = search.trimmed();
    QVariantList result;
    for (auto it = history_.crbegin(); it != history_.crend(); ++it) {
        const QVariantMap entry = it->toMap();
        if (!includeTests && entry.value("isTest").toBool()) continue;
        if (!cleanPlatform.isEmpty() &&
            entry.value("senderPlatform").toString() != cleanPlatform &&
            entry.value("targetPlatform").toString() != cleanPlatform) continue;
        if (!cleanItemId.isEmpty() &&
            entry.value("itemId").toString() != cleanItemId) continue;
        if (!cleanSearch.isEmpty()) {
            const QString searchable = QStringList{
                entry.value("senderUsername").toString(),
                entry.value("senderDisplayName").toString(),
                entry.value("targetUsername").toString(),
                entry.value("targetDisplayName").toString(),
                entry.value("itemName").toString(),
                entry.value("itemId").toString(),
                entry.value("senderPlatform").toString(),
                entry.value("targetPlatform").toString()
            }.join(QLatin1Char(' '));
            if (!searchable.contains(cleanSearch, Qt::CaseInsensitive)) continue;
        }
        result.push_back(entry);
        if (result.size() >= safeLimit) break;
    }
    return result;
}

QVariantMap ThrowablesEngine::historyStats() const
{
    QVariantMap byPlatform = {
        {"tiktok", 0}, {"youtube", 0}, {"simulasi", 0}
    };
    QHash<QString, QVariantMap> itemCounts;
    int totalThrows = 0;
    int totalPointsSpent = 0;
    int crossPlatformThrows = 0;
    for (auto it = history_.crbegin(); it != history_.crend(); ++it) {
        const QVariantMap row = it->toMap();
        if (row.value("isTest").toBool() ||
            row.value("status").toString() != "completed") continue;
        ++totalThrows;
        totalPointsSpent += row.value("pointsSpent").toInt();
        const QString senderPlatform = row.value("senderPlatform").toString();
        const QString targetPlatform = row.value("targetPlatform").toString();
        byPlatform.insert(senderPlatform, byPlatform.value(senderPlatform).toInt() + 1);
        if (senderPlatform != targetPlatform) ++crossPlatformThrows;

        const QString itemId = row.value("itemId").toString();
        QVariantMap count = itemCounts.value(itemId);
        if (count.isEmpty()) {
            count = {
                {"itemId", itemId},
                {"itemName", row.value("itemName")},
                {"itemIcon", row.value("itemIcon")},
                {"count", 0}
            };
        }
        count.insert("count", count.value("count").toInt() + 1);
        itemCounts.insert(itemId, count);
    }
    QVariantMap topItem;
    for (auto it = itemCounts.cbegin(); it != itemCounts.cend(); ++it) {
        const QVariantMap item = it.value();
        if (topItem.isEmpty() || item.value("count").toInt() >
                topItem.value("count").toInt()) {
            topItem = item;
        }
    }
    return {
        {"totalThrows", totalThrows},
        {"totalPointsSpent", totalPointsSpent},
        {"crossPlatformThrows", crossPlatformThrows},
        {"topItem", topItem.isEmpty() ? QVariant() : QVariant(topItem)},
        {"byPlatform", byPlatform}
    };
}

QVariantMap ThrowablesEngine::settings() const
{
    return settings_;
}

QString ThrowablesEngine::storageError() const
{
    return storageError_;
}

QVariantMap ThrowablesEngine::customPositions() const
{
    return positions_;
}

QVariantList ThrowablesEngine::activePlayers(int limit) const
{
    QVector<QVariantMap> sorted;
    sorted.reserve(activePlayers_.size());
    for (const QVariantMap &player : activePlayers_) {
        sorted.push_back(player);
    }
    std::sort(sorted.begin(), sorted.end(), [](const QVariantMap &left,
                                               const QVariantMap &right) {
        return left.value("lastSeenAt").toLongLong() >
            right.value("lastSeenAt").toLongLong();
    });
    QVariantList result;
    const int count = std::min(std::clamp(limit, 1, kMaximumActivePlayers),
                               static_cast<int>(sorted.size()));
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        result.push_back(sorted.at(index));
    }
    return result;
}

QVariantMap ThrowablesEngine::platformSnapshot() const
{
    const QVariant tiktokLastEvent = tiktokLastEventAt_ > 0
        ? QVariant(tiktokLastEventAt_) : QVariant();
    const QVariant youtubeLastEvent = youtubeLastEventAt_ > 0
        ? QVariant(youtubeLastEventAt_) : QVariant();
    return {
        {"tiktok", QVariantMap{
            {"connected", false},
            {"username", QVariant()},
            {"viewerCount", 0},
            {"lastEventAt", tiktokLastEvent}
        }},
        {"youtube", QVariantMap{
            {"connected", false},
            {"channelId", QVariant()},
            {"activeVideoId", QVariant()},
            {"viewerCount", 0},
            {"lastEventAt", youtubeLastEvent}
        }}
    };
}

QVariantMap ThrowablesEngine::observePlayer(
    const QString &rawPlatform, const QString &rawPlatformUserId,
    const QString &rawUsername, const QString &rawDisplayName,
    const QString &sourceEvent)
{
    const QString platform = normalizedPlatform(rawPlatform);
    QString platformUserId = rawPlatformUserId.trimmed();
    QString username = rawUsername.trimmed();
    QString displayName = rawDisplayName.trimmed();
    while (username.startsWith(QLatin1Char('@'))) username.remove(0, 1);
    while (displayName.startsWith(QLatin1Char('@'))) displayName.remove(0, 1);
    static const QRegularExpression controls(QStringLiteral("[\\x00-\\x1F\\x7F]"));
    if (platform.isEmpty() || platformUserId.isEmpty() ||
        platformUserId.size() > 128 || username.isEmpty() ||
        username.size() > 128 || displayName.size() > 128 ||
        controls.match(platformUserId).hasMatch() ||
        controls.match(username).hasMatch() ||
        controls.match(displayName).hasMatch()) {
        return {};
    }

    username = username.left(128);
    displayName = displayName.isEmpty() ? username : displayName.left(128);
    const QString key = playerKey(platform, platformUserId);
    const QVariantMap existing = activePlayers_.value(key);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QVariantMap player = {
        {"key", key},
        {"platform", platform},
        {"platformUserId", platformUserId},
        {"username", username},
        {"displayName", displayName},
        {"avatarUrl", QVariant()},
        {"firstSeenAt", existing.value("firstSeenAt", now)},
        {"lastSeenAt", now},
        {"lastEvent", sourceEvent.trimmed().left(32).isEmpty()
                          ? QStringLiteral("chat")
                          : sourceEvent.trimmed().left(32)},
        {"source", "simulation"}
    };
    activePlayers_.insert(key, player);
    if (platform == "tiktok") {
        tiktokLastEventAt_ = now;
    } else if (platform == "youtube") {
        youtubeLastEventAt_ = now;
    }
    if (activePlayers_.size() > kMaximumActivePlayers) {
        auto oldest = activePlayers_.cbegin();
        for (auto it = activePlayers_.cbegin(); it != activePlayers_.cend(); ++it) {
            if (it.value().value("lastSeenAt").toLongLong() <
                oldest.value().value("lastSeenAt").toLongLong()) {
                oldest = it;
            }
        }
        activePlayers_.remove(oldest.key());
    }
    emit stateChanged();
    return player;
}

QVariantMap ThrowablesEngine::resolveActivePlayer(
    const QString &rawTarget, const QString &senderPlatform,
    const QString &senderPlatformUserId) const
{
    const QString raw = rawTarget.trimmed();
    const QRegularExpression prefixPattern(
        QStringLiteral("^(tiktok|tt|youtube|yt|simulasi)\\s*:\\s*(.+)$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch prefixMatch = prefixPattern.match(raw);
    QString platformHint;
    QString query = raw;
    if (prefixMatch.hasMatch()) {
        platformHint = normalizedPlatform(prefixMatch.captured(1));
        query = prefixMatch.captured(2).trimmed();
    }
    while (query.startsWith(QLatin1Char('@'))) query.remove(0, 1);
    const QString cleanQuery = query.trimmed().toLower();
    if (cleanQuery.isEmpty()) {
        return {
            {"status", "invalid_target"},
            {"reason", "empty_target"},
            {"candidates", QVariantList{}}
        };
    }

    QVariantList candidates;
    for (const QVariantMap &player : activePlayers_) {
        if (!platformHint.isEmpty() &&
            player.value("platform").toString() != platformHint) {
            continue;
        }
        const auto matches = [&cleanQuery](const QString &value) {
            QString clean = value.trimmed();
            while (clean.startsWith(QLatin1Char('@'))) clean.remove(0, 1);
            return clean.compare(cleanQuery, Qt::CaseInsensitive) == 0;
        };
        if (matches(player.value("username").toString()) ||
            matches(player.value("displayName").toString()) ||
            matches(player.value("platformUserId").toString())) {
            QVariantMap candidate = player;
            candidate.insert("source", "simulation");
            candidates.push_back(candidate);
        }
    }
    if (candidates.isEmpty()) {
        return {
            {"status", "not_found"},
            {"platformHint", platformHint.isEmpty() ? QVariant() : QVariant(platformHint)},
            {"query", query},
            {"candidates", candidates}
        };
    }
    if (candidates.size() > 1 && platformHint.isEmpty() &&
        settings_.value("allowSamePlatformWithoutPrefix").toBool()) {
        const QString normalizedSender =
            normalizedPlatform(senderPlatform);
        if (!normalizedSender.isEmpty()) {
            QVariantList samePlatform;
            for (const QVariant &entry : candidates) {
                const QVariantMap candidate = entry.toMap();
                if (candidate.value("platform").toString() == normalizedSender) {
                    samePlatform.push_back(candidate);
                }
            }
            if (samePlatform.size() == 1) {
                candidates = samePlatform;
            }
        }
    }
    if (candidates.size() > 1) {
        return {
            {"status", "ambiguous"},
            {"query", query},
            {"candidates", candidates}
        };
    }

    const QVariantMap target = candidates.first().toMap();
    const QString senderPlatformNormalized = normalizedPlatform(senderPlatform);
    const QString senderKey = senderPlatformNormalized.isEmpty() ||
            senderPlatformUserId.trimmed().isEmpty()
        ? QString()
        : playerKey(senderPlatformNormalized, senderPlatformUserId);
    if (!senderKey.isEmpty() && senderKey == target.value("key").toString()) {
        return {
            {"status", "self_throw"},
            {"target", target},
            {"candidates", candidates}
        };
    }
    return {
        {"status", "found"},
        {"player", target},
        {"candidates", candidates}
    };
}

QVariantMap ThrowablesEngine::resolvePlayerCoordinates(
    const QString &platform, const QString &platformUserId,
    const QString &aspect, int preferredOffset) const
{
    const QString key = playerKey(platform, platformUserId);
    const int slotCount =
        aspect == "9:16" ? kPortraitSlots.size() : kLandscapeSlots.size();
    const QVariantMap custom = positions_.value(key).toMap();
    if (!custom.isEmpty()) {
        QVariantMap coordinates = custom.value(
            aspect == "9:16" ? "portrait" : "landscape").toMap();
        if (coordinates.isEmpty()) {
            coordinates = custom.value("landscape").toMap();
        }
        coordinates.insert("anchor", "custom");
        coordinates.insert("custom", true);
        coordinates.insert("slotIndex", -1);
        return coordinates;
    }

    const int slotIndex = static_cast<int>(
        (positionHash(key) + static_cast<quint64>(preferredOffset)) %
        static_cast<quint64>(slotCount));
    PositionSlot slot;
    if (aspect == "9:16") {
        slot = kPortraitSlots.at(slotIndex);
    } else {
        slot = kLandscapeSlots.at(slotIndex);
    }
    return {
        {"xPct", slot.xPct}, {"yPct", slot.yPct},
        {"anchor", QString::fromLatin1(slot.anchor)},
        {"custom", false}, {"slotIndex", slotIndex}
    };
}

QVariantMap ThrowablesEngine::resolveThrowPair(
    const QString &senderPlatform, const QString &senderId,
    const QString &targetPlatform, const QString &targetId) const
{
    const auto resolveAspect = [this, &senderPlatform, &senderId,
                                &targetPlatform, &targetId](const QString &aspect) {
        QVariantMap from = resolvePlayerCoordinates(senderPlatform, senderId, aspect, 0);
        QVariantMap to = resolvePlayerCoordinates(targetPlatform, targetId, aspect, 1);
        const double dx = from.value("xPct").toDouble() - to.value("xPct").toDouble();
        const double dy = from.value("yPct").toDouble() - to.value("yPct").toDouble();
        if (std::sqrt(dx * dx + dy * dy) < 22.0) {
            const int slotCount =
                aspect == "9:16" ? kPortraitSlots.size() : kLandscapeSlots.size();
            if (!to.value("custom").toBool()) {
                const int fromIndex = std::max(0, from.value("slotIndex").toInt());
                const int alternate =
                    (fromIndex + slotCount / 2) % slotCount;
                PositionSlot slot;
                if (aspect == "9:16") {
                    slot = kPortraitSlots.at(alternate);
                } else {
                    slot = kLandscapeSlots.at(alternate);
                }
                to = {
                    {"xPct", slot.xPct}, {"yPct", slot.yPct},
                    {"anchor", QString::fromLatin1(slot.anchor)},
                    {"custom", false}, {"slotIndex", alternate}
                };
            } else {
                to.insert("xPct", from.value("xPct").toDouble() < 50.0 ? 80.0 : 20.0);
                to.insert("yPct", from.value("yPct").toDouble() < 50.0 ? 72.0 : 28.0);
            }
        }
        return QVariantMap{{"from", from}, {"to", to}};
    };
    return {
        {"16:9", resolveAspect("16:9")},
        {"9:16", resolveAspect("9:16")}
    };
}

QVariantMap ThrowablesEngine::queueStatus() const
{
    return {
        {"maxQueueSize", settings_.value("maxQueueSize")},
        {"maxConcurrent", settings_.value("maxConcurrent")},
        {"queuedCount", queue_.size()},
        {"pendingCount", pendingPaidThrows_.size()},
        {"activeCount", activeEvents_.size()},
        {"processedCount", static_cast<qint64>(processedCount_)},
        {"droppedCount", static_cast<qint64>(droppedCount_)}
    };
}

bool ThrowablesEngine::enqueueEvent(
    const QVariantMap &event, int priority, QString &reason)
{
    const QString eventId = event.value("id").toString();
    if (eventId.isEmpty()) {
        reason = "invalid_payload";
        return false;
    }
    const int maximum = settings_.value("maxQueueSize").toInt();
    const int capacity = pendingPaidThrows_.isEmpty() && priority > 0
        ? maximum + 5
        : maximum - pendingPaidThrows_.size();
    if (queue_.size() >= capacity) {
        ++droppedCount_;
        reason = "queue_full";
        emit stateChanged();
        return false;
    }

    const QVariantMap entry = {
        {"payload", event},
        {"priority", priority},
        {"enqueuedAt", QDateTime::currentMSecsSinceEpoch()}
    };
    if (priority > 0) {
        auto position = std::find_if(queue_.begin(), queue_.end(), [priority](const QVariantMap &item) {
            return item.value("priority").toInt() < priority;
        });
        queue_.insert(position - queue_.begin(), entry);
    } else {
        queue_.push_back(entry);
    }
    reason.clear();
    pumpQueue();
    return true;
}

void ThrowablesEngine::pumpQueue()
{
    const int maximumConcurrent = settings_.value("maxConcurrent").toInt();
    while (activeEvents_.size() < maximumConcurrent && !queue_.isEmpty()) {
        const QVariantMap entry = queue_.takeFirst();
        const QVariantMap event = entry.value("payload").toMap();
        const QString eventId = event.value("id").toString();
        const int duration = std::clamp(
            event.value("item").toMap().value("durationMs").toInt(), 600, 15000);
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [this, eventId] {
            completeEvent(eventId);
        });
        activeEvents_.insert(eventId, event);
        activeTimers_.insert(eventId, timer);
        ++processedCount_;
        timer->start(duration + 350);
        emit eventDispatched(event);
    }
}

void ThrowablesEngine::completeEvent(const QString &eventId)
{
    QTimer *timer = activeTimers_.take(eventId);
    activeEvents_.remove(eventId);
    if (timer) {
        timer->deleteLater();
    }
    pumpQueue();
    emit stateChanged();
}

QVariantMap ThrowablesEngine::validateItem(
    const QVariantMap &input, const QVariantMap *existing, QString &reason) const
{
    const QString id = existing
        ? existing->value("id").toString()
        : slugifyId(input.value("id", input.value("name")).toString());
    if (id.size() < 2) {
        reason = "invalid_item_id";
        return {};
    }

    const QString name = input.value("name", existing ? existing->value("name") : QVariant())
                             .toString().trimmed();
    const QString icon = input.value("icon", existing ? existing->value("icon") : QVariant("🎯"))
                             .toString().trimmed();
    if (name.isEmpty() || name.size() > 40) {
        reason = "invalid_item_name";
        return {};
    }
    if (icon.isEmpty() || icon.size() > 16) {
        reason = "invalid_item_icon";
        return {};
    }

    int price = 50;
    int duration = 2000;
    int cooldown = 5000;
    int sortOrder = items_.size() + 1;
    if (existing) {
        price = existing->value("price").toInt();
        duration = existing->value("durationMs").toInt();
        cooldown = existing->value("cooldownMs").toInt();
        sortOrder = existing->value("sortOrder").toInt();
    }
    if (input.contains("price") && !safeInteger(input.value("price"), 0, 1000000, price)) {
        reason = "invalid_item_price";
        return {};
    }
    if (input.contains("durationMs") &&
        !safeInteger(input.value("durationMs"), 600, 12000, duration)) {
        reason = "invalid_duration_ms";
        return {};
    }
    if (input.contains("cooldownMs") &&
        !safeInteger(input.value("cooldownMs"), 0, 600000, cooldown)) {
        reason = "invalid_cooldown_ms";
        return {};
    }
    if (input.contains("sortOrder") &&
        !safeInteger(input.value("sortOrder"), -100000, 100000, sortOrder)) {
        reason = "invalid_sort_order";
        return {};
    }

    const QString throwAnimation = input.value(
        "throwAnimation", existing ? existing->value("throwAnimation") : QVariant("arc"))
                                      .toString();
    const QString impactAnimation = input.value(
        "impactAnimation", existing ? existing->value("impactAnimation") : QVariant("splat"))
                                       .toString();
    const QString soundEffect = input.value(
        "soundEffect", existing ? existing->value("soundEffect") : QVariant("slap"))
                                   .toString();
    if (!kThrowAnimations.contains(throwAnimation)) {
        reason = "invalid_throw_animation";
        return {};
    }
    if (!kImpactAnimations.contains(impactAnimation)) {
        reason = "invalid_impact_animation";
        return {};
    }
    if (!kSoundEffects.contains(soundEffect)) {
        reason = "invalid_sound_effect";
        return {};
    }
    if (input.contains("enabled") && input.value("enabled").metaType().id() != QMetaType::Bool) {
        reason = "invalid_enabled";
        return {};
    }

    return {
        {"id", id}, {"name", name}, {"icon", icon}, {"price", price},
        {"throwAnimation", throwAnimation}, {"impactAnimation", impactAnimation},
        {"soundEffect", soundEffect}, {"durationMs", duration},
        {"cooldownMs", cooldown},
        {"enabled", input.contains("enabled")
                ? input.value("enabled").toBool()
                : (existing ? existing->value("enabled").toBool() : true)},
        {"sortOrder", sortOrder},
        {"isDefault", existing ? existing->value("isDefault").toBool() : false},
        {"description", input.value(
            "description", existing ? existing->value("description") : QVariant())
                            .toString().trimmed().left(200)}
    };
}

bool ThrowablesEngine::load()
{
    const QFileInfo info(filePath_);
    if (!info.exists()) {
        return save();
    }
    if (info.size() > kMaximumStoreBytes) {
        storageError_ = "Throwables store exceeds the 1 MiB size limit.";
        emit persistenceError(storageError_);
        return false;
    }

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        storageError_ = file.errorString();
        emit persistenceError(storageError_);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    const QJsonObject root = document.object();
    const int schemaVersion = root.value("version").toInt();
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        (schemaVersion < 1 || schemaVersion > 3) ||
        !root.value("items").isArray() || !root.value("settings").isObject() ||
        (schemaVersion >= 2 && !root.value("history").isArray()) ||
        (schemaVersion >= 3 && !root.value("positions").isObject())) {
        storageError_ = QStringLiteral("Invalid Throwables store: %1")
                            .arg(parseError.errorString());
        emit persistenceError(storageError_);
        return false;
    }

    QVariantList loadedItems;
    QSet<QString> loadedIds;
    for (const QJsonValue &value : root.value("items").toArray()) {
        if (!value.isObject()) {
            storageError_ = "Invalid item in Throwables store.";
            emit persistenceError(storageError_);
            return false;
        }
        QString reason;
        const QVariantMap sourceItem = value.toObject().toVariantMap();
        const QVariantMap item = validateItem(sourceItem, nullptr, reason);
        if (item.isEmpty()) {
            storageError_ = QStringLiteral("Invalid stored Throwables item: %1").arg(reason);
            emit persistenceError(storageError_);
            return false;
        }
        const QString itemId = item.value("id").toString();
        if (loadedIds.contains(itemId)) {
            storageError_ = QStringLiteral("Duplicate Throwables item ID: %1").arg(itemId);
            emit persistenceError(storageError_);
            return false;
        }
        loadedIds.insert(itemId);
        QVariantMap restoredItem = item;
        if (sourceItem.contains("isDefault")) {
            if (sourceItem.value("isDefault").metaType().id() != QMetaType::Bool) {
                storageError_ = "Invalid isDefault value in Throwables store.";
                emit persistenceError(storageError_);
                return false;
            }
            restoredItem.insert("isDefault", sourceItem.value("isDefault"));
        }
        loadedItems.push_back(restoredItem);
    }
    QVariantList loadedHistory;
    if (schemaVersion >= 2) {
        const QJsonArray rows = root.value("history").toArray();
        if (rows.size() > kMaximumHistoryEntries) {
            storageError_ = "Throwables history exceeds the 2000 entry limit.";
            emit persistenceError(storageError_);
            return false;
        }
        for (const QJsonValue &value : rows) {
            if (!value.isObject()) {
                storageError_ = "Invalid entry in Throwables history.";
                emit persistenceError(storageError_);
                return false;
            }
            const QVariantMap row = value.toObject().toVariantMap();
            QString reason;
            if (!validateHistoryRow(row, reason)) {
                storageError_ = QStringLiteral("Invalid stored Throwables history: %1")
                                    .arg(reason);
                emit persistenceError(storageError_);
                return false;
            }
            loadedHistory.push_back(row);
        }
    }
    history_ = loadedHistory;
    QVariantMap loadedPositions;
    if (schemaVersion >= 3) {
        const QVariantMap storedPositions = root.value("positions").toObject().toVariantMap();
        if (storedPositions.size() > kMaximumCustomPositions) {
            storageError_ = "Throwables custom positions exceed the 500 entry limit.";
            emit persistenceError(storageError_);
            return false;
        }
        for (auto it = storedPositions.cbegin(); it != storedPositions.cend(); ++it) {
            const QVariantMap position = it.value().toMap();
            const QString platform = normalizedPlatform(position.value("platform").toString());
            const QString userId = position.value("platformUserId").toString().trimmed();
            const QVariantMap landscape = position.value("landscape").toMap();
            const QVariantMap portrait = position.value("portrait").toMap();
            if (platform.isEmpty() || userId.isEmpty() || userId.size() > 128 ||
                playerKey(platform, userId) != it.key() ||
                !validPositionCoordinates(landscape) ||
                !validPositionCoordinates(portrait) ||
                position.value("label").toString().size() > 64 ||
                position.value("updatedAt").toString().isEmpty()) {
                storageError_ = QStringLiteral("Invalid custom Throwables position: %1")
                                    .arg(it.key());
                emit persistenceError(storageError_);
                return false;
            }
            loadedPositions.insert(it.key(), position);
        }
    }
    positions_ = loadedPositions;
    const bool reseedDefaults = loadedItems.isEmpty();
    items_ = reseedDefaults ? defaultItems() : loadedItems;
    settings_ = defaultSettings();
    const QVariantMap storedSettings = root.value("settings").toObject().toVariantMap();
    const QStringList booleanKeys = {
        "enabled", "overlayEnabled", "showInMainOverlay", "muted",
        "showSenderBadge", "showTargetBadge", "allowSamePlatformWithoutPrefix"
    };
    for (const QString &key : booleanKeys) {
        if (storedSettings.contains(key)) {
            if (storedSettings.value(key).metaType().id() != QMetaType::Bool) {
                storageError_ = QStringLiteral("Invalid stored Throwables setting: %1").arg(key);
                emit persistenceError(storageError_);
                return false;
            }
            settings_.insert(key, storedSettings.value(key));
        }
    }
    for (const auto &setting : {
             QPair<QString, QStringList>{"layoutMode", {"auto", "16:9", "9:16"}},
             QPair<QString, QStringList>{"overlayPosition", {"full", "top", "bottom"}}}) {
        if (storedSettings.contains(setting.first)) {
            const QString value = storedSettings.value(setting.first).toString();
            if (!setting.second.contains(value)) {
                storageError_ = QStringLiteral("Invalid stored Throwables setting: %1")
                                    .arg(setting.first);
                emit persistenceError(storageError_);
                return false;
            }
            settings_.insert(setting.first, value);
        }
    }
    for (const auto &setting : {
             QPair<QString, QPair<double, double>>{"overlayScale", {0.5, 1.8}},
             QPair<QString, QPair<double, double>>{"volume", {0.0, 1.0}}}) {
        if (storedSettings.contains(setting.first)) {
            bool ok = false;
            const double value = storedSettings.value(setting.first).toDouble(&ok);
            if (!ok || value < setting.second.first || value > setting.second.second) {
                storageError_ = QStringLiteral("Invalid stored Throwables setting: %1")
                                    .arg(setting.first);
                emit persistenceError(storageError_);
                return false;
            }
            settings_.insert(setting.first, value);
        }
    }
    for (const auto &setting : {
             QPair<QString, QPair<int, int>>{"maxQueueSize", {5, 500}},
             QPair<QString, QPair<int, int>>{"maxConcurrent", {1, 16}},
             QPair<QString, QPair<int, int>>{"userRateLimitMs", {0, 30000}}}) {
        if (storedSettings.contains(setting.first)) {
            int value = 0;
            if (!safeInteger(storedSettings.value(setting.first),
                             setting.second.first, setting.second.second, value)) {
                storageError_ = QStringLiteral("Invalid stored Throwables setting: %1")
                                    .arg(setting.first);
                emit persistenceError(storageError_);
                return false;
            }
            settings_.insert(setting.first, value);
        }
    }
    return reseedDefaults ? save() : true;
}

bool ThrowablesEngine::save()
{
    if (!storageError_.isEmpty()) {
        emit persistenceError(storageError_);
        return false;
    }
    if (!QDir().mkpath(QFileInfo(filePath_).absolutePath())) {
        storageError_ = "Cannot create Throwables data directory.";
        emit persistenceError(storageError_);
        return false;
    }

    QJsonObject root;
    root.insert("version", 3);
    root.insert("items", QJsonArray::fromVariantList(items_));
    root.insert("settings", QJsonObject::fromVariantMap(settings_));
    root.insert("history", QJsonArray::fromVariantList(history_));
    root.insert("positions", QJsonObject::fromVariantMap(positions_));
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (bytes.size() > kMaximumStoreBytes) {
        storageError_ = "Throwables store exceeds the 1 MiB size limit.";
        emit persistenceError(storageError_);
        return false;
    }
    QSaveFile file(filePath_);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit()) {
        storageError_ = file.errorString();
        emit persistenceError(storageError_);
        return false;
    }
    return true;
}

bool ThrowablesEngine::persistMutation()
{
    if (!save()) {
        return false;
    }
    emit stateChanged();
    return true;
}

ThrowablesResult ThrowablesEngine::createItem(const QVariantMap &input)
{
    QString reason;
    const QVariantMap item = validateItem(input, nullptr, reason);
    if (item.isEmpty()) return {false, 400, reason, {}};
    for (const QVariant &existing : items_) {
        if (existing.toMap().value("id") == item.value("id")) {
            return {false, 409, "item_already_exists", {}};
        }
    }
    items_.push_back(item);
    if (!persistMutation()) {
        items_.removeLast();
        return {false, 500, "persistence_failed", {}};
    }
    return {true, 201, {}, {{"item", item}}};
}

ThrowablesResult ThrowablesEngine::updateItem(const QString &id, const QVariantMap &input)
{
    const QString cleanId = slugifyId(id);
    for (qsizetype index = 0; index < items_.size(); ++index) {
        const QVariantMap existing = items_.at(index).toMap();
        if (existing.value("id").toString() != cleanId) continue;
        QString reason;
        const QVariantMap item = validateItem(input, &existing, reason);
        if (item.isEmpty()) return {false, 400, reason, {}};
        items_[index] = item;
        if (!persistMutation()) {
            items_[index] = existing;
            return {false, 500, "persistence_failed", {}};
        }
        return {true, 200, {}, {{"item", item}}};
    }
    return {false, 404, "item_not_found", {}};
}

ThrowablesResult ThrowablesEngine::deleteItem(const QString &id)
{
    const QString cleanId = slugifyId(id);
    for (qsizetype index = 0; index < items_.size(); ++index) {
        const QVariantMap item = items_.at(index).toMap();
        if (item.value("id").toString() != cleanId) continue;
        items_.removeAt(index);
        if (!persistMutation()) {
            items_.insert(index, item);
            return {false, 500, "persistence_failed", {}};
        }
        return {true, 200, {}, {{"id", cleanId}}};
    }
    return {false, 404, "item_not_found", {}};
}

ThrowablesResult ThrowablesEngine::resetItems()
{
    const QVariantList previous = items_;
    items_ = defaultItems();
    if (!persistMutation()) {
        items_ = previous;
        return {false, 500, "persistence_failed", {}};
    }
    return {true, 200, {}, {{"items", listItems()}}};
}

ThrowablesResult ThrowablesEngine::saveSettings(const QVariantMap &patch)
{
    QVariantMap next = settings_;
    const QStringList boolKeys = {
        "enabled", "overlayEnabled", "showInMainOverlay", "muted",
        "showSenderBadge", "showTargetBadge", "allowSamePlatformWithoutPrefix"
    };
    for (const QString &key : boolKeys) {
        if (patch.contains(key)) {
            if (patch.value(key).metaType().id() != QMetaType::Bool) {
                return {false, 400, QStringLiteral("invalid_%1").arg(key), {}};
            }
            next.insert(key, patch.value(key));
        }
    }
    if (patch.contains("layoutMode")) {
        const QString value = patch.value("layoutMode").toString();
        if (!QStringList{"auto", "16:9", "9:16"}.contains(value))
            return {false, 400, "invalid_layoutMode", {}};
        next.insert("layoutMode", value);
    }
    if (patch.contains("overlayPosition")) {
        const QString value = patch.value("overlayPosition").toString();
        if (!QStringList{"full", "top", "bottom"}.contains(value))
            return {false, 400, "invalid_overlayPosition", {}};
        next.insert("overlayPosition", value);
    }
    if (patch.contains("overlayScale")) {
        bool ok = false;
        const double value = patch.value("overlayScale").toDouble(&ok);
        if (!ok || value < 0.5 || value > 1.8)
            return {false, 400, "invalid_overlayScale", {}};
        next.insert("overlayScale", qRound(value * 100.0) / 100.0);
    }
    if (patch.contains("volume")) {
        bool ok = false;
        const double value = patch.value("volume").toDouble(&ok);
        if (!ok || value < 0.0 || value > 1.0)
            return {false, 400, "invalid_volume", {}};
        next.insert("volume", qRound(value * 100.0) / 100.0);
    }
    const QList<QPair<QString, QPair<int, int>>> integerSettings = {
        {"maxQueueSize", {5, 500}},
        {"maxConcurrent", {1, 16}},
        {"userRateLimitMs", {0, 30000}}
    };
    for (const auto &setting : integerSettings) {
        if (!patch.contains(setting.first)) continue;
        int value = 0;
        if (!safeInteger(patch.value(setting.first), setting.second.first,
                         setting.second.second, value)) {
            return {false, 400, QStringLiteral("invalid_%1").arg(setting.first), {}};
        }
        next.insert(setting.first, value);
    }
    if (patch.contains("maxQueueSize") && !pendingPaidThrows_.isEmpty() &&
        next.value("maxQueueSize").toInt() <
            queue_.size() + pendingPaidThrows_.size()) {
        return {false, 409, "queue_capacity_has_pending_reservations", {}};
    }

    const QVariantMap previous = settings_;
    settings_ = next;
    if (!save()) {
        settings_ = previous;
        return {false, 500, "persistence_failed", {}};
    }
    pumpQueue();
    emit stateChanged();
    emit settingsChanged(settings_);
    return {true, 200, {}, {{"settings", settings_}}};
}

ThrowablesResult ThrowablesEngine::savePlayerPosition(const QVariantMap &input)
{
    const QString rawPlatform = input.value("platform").toString().trimmed();
    const QString userId = input.value("platformUserId").toString().trimmed();
    if (rawPlatform.isEmpty() || userId.isEmpty() || userId.size() > 128 ||
        userId.contains(QRegularExpression("[\\x00-\\x1F\\x7F]"))) {
        return {false, 400, "missing_player_identity", {}};
    }
    const QString normalized = normalizedPlatform(rawPlatform);
    const QString platform = normalized.isEmpty() ? QStringLiteral("tiktok") : normalized;

    const QString key = playerKey(platform, userId);
    if (!positions_.contains(key) && positions_.size() >= kMaximumCustomPositions) {
        return {false, 400, "position_limit_reached", {}};
    }
    const QVariantMap landscapeInput = input.value("landscape").toMap();
    const QVariantMap portraitInput = input.value("portrait").toMap();
    const double xPct = clampPositionPct(
        input.contains("xPct") ? input.value("xPct") : landscapeInput.value("xPct"), 20.0);
    const double yPct = clampPositionPct(
        input.contains("yPct") ? input.value("yPct") : landscapeInput.value("yPct"), 30.0);
    const QVariant portraitX = portraitInput.contains("xPct")
        ? portraitInput.value("xPct") : input.value("xPct");
    const QVariant portraitY = portraitInput.contains("yPct")
        ? portraitInput.value("yPct") : input.value("yPct");
    QString label = input.value("label").toString().trimmed();
    label = label.left(64);

    const QVariantMap position = {
        {"platform", platform},
        {"platformUserId", userId},
        {"label", label},
        {"landscape", QVariantMap{
            {"xPct", xPct}, {"yPct", yPct}
        }},
        {"portrait", QVariantMap{
            {"xPct", clampPositionPct(portraitX, 24.0)},
            {"yPct", clampPositionPct(portraitY, 28.0)}
        }},
        {"updatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}
    };
    const QVariantMap previous = positions_;
    positions_.insert(key, position);
    if (!save()) {
        positions_ = previous;
        return {false, 500, "persistence_failed", {}};
    }
    emit stateChanged();
    return {true, 200, {}, {{"position", position}}};
}

ThrowablesResult ThrowablesEngine::removePlayerPosition(const QVariantMap &input)
{
    const QString rawPlatform = input.value("platform").toString().trimmed();
    const QString userId = input.value("platformUserId").toString().trimmed();
    if (rawPlatform.isEmpty() || userId.isEmpty() || userId.size() > 128 ||
        userId.contains(QRegularExpression("[\\x00-\\x1F\\x7F]"))) {
        return {false, 400, "missing_player_identity", {}};
    }
    const QString normalized = normalizedPlatform(rawPlatform);
    const QString platform = normalized.isEmpty() ? QStringLiteral("tiktok") : normalized;
    const QString key = playerKey(platform, userId);
    if (!positions_.contains(key)) {
        return {true, 200, {}, {{"removed", false}}};
    }
    const QVariantMap previous = positions_;
    positions_.remove(key);
    if (!save()) {
        positions_ = previous;
        return {false, 500, "persistence_failed", {}};
    }
    emit stateChanged();
    return {true, 200, {}, {{"removed", true}}};
}

ThrowablesResult ThrowablesEngine::reservePaidThrow(
    const QVariantMap &senderInput,
    const QVariantMap &targetInput,
    const QString &itemId,
    const QString &eventId)
{
    if (!settings_.value("enabled").toBool()) {
        return {false, 403, "system_disabled", {}};
    }
    if (!storageError_.isEmpty()) {
        return {false, 503, "persistence_unavailable", {}};
    }

    const auto normalizedIdentity = [](const QVariantMap &input) {
        QVariantMap identity = input;
        const QString platform = normalizedPlatform(
            input.value("platform").toString());
        const QString platformUserId =
            input.value("platformUserId").toString().trimmed();
        QString username = input.value("username").toString().trimmed();
        QString displayName = input.value("displayName").toString().trimmed();
        while (username.startsWith(QLatin1Char('@'))) username.remove(0, 1);
        while (displayName.startsWith(QLatin1Char('@'))) displayName.remove(0, 1);
        static const QRegularExpression controls(QStringLiteral("[\\x00-\\x1F\\x7F]"));
        if (platform.isEmpty() || platformUserId.isEmpty() ||
            platformUserId.size() > 128 || username.isEmpty() ||
            username.size() > 128 || displayName.size() > 128 ||
            controls.match(platformUserId).hasMatch() ||
            controls.match(username).hasMatch() ||
            controls.match(displayName).hasMatch()) {
            return QVariantMap{};
        }
        identity.insert("platform", platform);
        identity.insert("platformUserId", platformUserId);
        identity.insert("username", username);
        identity.insert("displayName", displayName.isEmpty() ? username : displayName);
        identity.insert("key", playerKey(platform, platformUserId));
        return identity;
    };
    const QVariantMap sender = normalizedIdentity(senderInput);
    const QVariantMap target = normalizedIdentity(targetInput);
    if (sender.isEmpty() || target.isEmpty()) {
        return {false, 400, "invalid_player_identity", {}};
    }
    if (sender.value("key") == target.value("key")) {
        return {false, 400, "self_throw", {}};
    }

    static const QRegularExpression eventPattern(
        QStringLiteral("^[A-Za-z0-9._:-]{1,128}$"));
    const QString cleanEventId = eventId.trimmed();
    if (!eventPattern.match(cleanEventId).hasMatch()) {
        return {false, 400, "invalid_event_id", {}};
    }
    const QByteArray transactionMaterial = QStringList{
        sender.value("platform").toString(),
        sender.value("platformUserId").toString(),
        cleanEventId
    }.join(QLatin1Char('\n')).toUtf8();
    const QString transactionId = QStringLiteral("thr_%1").arg(
        QString::fromLatin1(
            QCryptographicHash::hash(
                transactionMaterial, QCryptographicHash::Sha256).toHex()));
    for (const QVariant &entry : history_) {
        const QVariantMap historyEntry = entry.toMap();
        if (historyEntry.value("id").toString() == transactionId ||
            historyEntry.value("transactionId").toString() == transactionId) {
            return {false, 409, "duplicate_event", {}};
        }
    }
    if (pendingPaidThrowEvents_.contains(transactionId)) {
        return {false, 409, "duplicate_event", {}};
    }

    QVariantMap selectedItem;
    for (const QVariant &entry : items_) {
        const QVariantMap item = entry.toMap();
        if (item.value("id").toString() == itemId.trimmed()) {
            selectedItem = item;
            break;
        }
    }
    if (selectedItem.isEmpty()) {
        return {false, 404, "item_not_found", {}};
    }
    if (!selectedItem.value("enabled").toBool()) {
        return {false, 400, "item_disabled", {}};
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = itemCooldowns_.begin(); it != itemCooldowns_.end();) {
        if (it.value() <= now) {
            it = itemCooldowns_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = userCooldowns_.begin(); it != userCooldowns_.end();) {
        if (it.value() <= now) {
            it = userCooldowns_.erase(it);
        } else {
            ++it;
        }
    }
    const QString senderKey = sender.value("key").toString();
    const int cooldownMs = selectedItem.value("cooldownMs").toInt();
    const QString cooldownKey = sender.value("key").toString() +
        QLatin1Char('|') + selectedItem.value("id").toString();
    const qint64 cooldownUntil = itemCooldowns_.value(cooldownKey);
    if (pendingPaidThrowCooldowns_.contains(cooldownKey)) {
        return {false, 429, "cooldown_active", {}};
    }
    if (cooldownUntil > now) {
        return {
            false, 429, "cooldown_active",
            {{"remainingMs", cooldownUntil - now}}
        };
    }
    const int userRateLimitMs = settings_.value("userRateLimitMs").toInt();
    const qint64 userCooldownUntil = userCooldowns_.value(senderKey);
    if (userCooldownUntil > now) {
        return {
            false, 429, "spam_rate_limited",
            {{"remainingMs", userCooldownUntil - now}}
        };
    }
    if (pendingPaidThrowUsers_.contains(senderKey)) {
        return {false, 429, "spam_rate_limited", {}};
    }
    const int capacity = settings_.value("maxQueueSize").toInt();
    if (queue_.size() + pendingPaidThrows_.size() >= capacity) {
        return {false, 409, "queue_full", {}};
    }

    const QString reservationId =
        QUuid::createUuid().toString(QUuid::WithoutBraces);
    pendingPaidThrows_.insert(reservationId, {
        {"eventId", cleanEventId},
        {"transactionId", transactionId},
        {"senderKey", senderKey},
        {"cooldownKey", cooldownKey},
        {"cooldownMs", cooldownMs},
        {"userRateLimitMs", userRateLimitMs},
        {"reservedAt", now},
        {"sender", sender},
        {"target", target},
        {"item", selectedItem}
    });
    pendingPaidThrowCooldowns_.insert(cooldownKey, reservationId);
    pendingPaidThrowUsers_.insert(senderKey, reservationId);
    pendingPaidThrowEvents_.insert(transactionId, reservationId);
    emit stateChanged();
    return {
        true, 200, {},
        {
            {"reservationId", reservationId},
            {"transactionId", transactionId},
            {"eventId", cleanEventId},
            {"item", selectedItem}
        }
    };
}

ThrowablesResult ThrowablesEngine::completePaidThrow(
    const QString &reservationId,
    qint64 senderBalanceAfter)
{
    const auto reservationIt = pendingPaidThrows_.constFind(reservationId);
    if (reservationIt == pendingPaidThrows_.cend()) {
        return {false, 404, "throw_reservation_not_found", {}};
    }
    if (senderBalanceAfter < 0 ||
        static_cast<double>(senderBalanceAfter) > 9007199254740991.0) {
        releasePaidThrowReservation(reservationId);
        emit stateChanged();
        return {false, 400, "invalid_balance", {}};
    }

    const QVariantMap reservation = reservationIt.value();
    const QVariantMap sender = reservation.value("sender").toMap();
    const QVariantMap target = reservation.value("target").toMap();
    const QVariantMap selectedItem = reservation.value("item").toMap();
    const QString transactionId = reservation.value("transactionId").toString();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString createdAt =
        QDateTime::fromMSecsSinceEpoch(now, QTimeZone::UTC).toString(Qt::ISODateWithMs);
    const int pointsSpent = selectedItem.value("price").toInt();
    const QVariantMap eventItem = {
        {"id", selectedItem.value("id")},
        {"name", selectedItem.value("name")},
        {"icon", selectedItem.value("icon")},
        {"price", pointsSpent},
        {"throwAnimation", selectedItem.value("throwAnimation")},
        {"impactAnimation", selectedItem.value("impactAnimation")},
        {"soundEffect", selectedItem.value("soundEffect")},
        {"durationMs", selectedItem.value("durationMs")}
    };
    const QVariantMap event = {
        {"id", transactionId},
        {"transactionId", transactionId},
        {"isTest", false},
        {"sender", QVariantMap{
            {"key", sender.value("key")},
            {"platform", sender.value("platform")},
            {"platformUserId", sender.value("platformUserId")},
            {"username", sender.value("username")},
            {"displayName", sender.value("displayName")},
            {"avatarUrl", sender.value("avatarUrl")}
        }},
        {"target", QVariantMap{
            {"key", target.value("key")},
            {"platform", target.value("platform")},
            {"platformUserId", target.value("platformUserId")},
            {"username", target.value("username")},
            {"displayName", target.value("displayName")},
            {"avatarUrl", target.value("avatarUrl")}
        }},
        {"item", eventItem},
        {"pointsSpent", pointsSpent},
        {"senderBalanceAfter", senderBalanceAfter},
        {"positions", resolveThrowPair(
            sender.value("platform").toString(),
            sender.value("platformUserId").toString(),
            target.value("platform").toString(),
            target.value("platformUserId").toString())},
        {"settingsSnapshot", QVariantMap{
            {"layoutMode", settings_.value("layoutMode")},
            {"overlayScale", settings_.value("overlayScale")},
            {"volume", settings_.value("volume")},
            {"muted", settings_.value("muted")},
            {"showSenderBadge", settings_.value("showSenderBadge")},
            {"showTargetBadge", settings_.value("showTargetBadge")}
        }},
        {"createdAt", createdAt},
        {"timestamp", now}
    };
    const QVariantMap historyEntry = {
        {"id", transactionId},
        {"transactionId", transactionId},
        {"senderPlatform", sender.value("platform")},
        {"senderPlatformUserId", sender.value("platformUserId")},
        {"senderUsername", sender.value("username")},
        {"senderDisplayName", sender.value("displayName")},
        {"targetPlatform", target.value("platform")},
        {"targetPlatformUserId", target.value("platformUserId")},
        {"targetUsername", target.value("username")},
        {"targetDisplayName", target.value("displayName")},
        {"itemId", selectedItem.value("id")},
        {"itemName", selectedItem.value("name")},
        {"itemIcon", selectedItem.value("icon")},
        {"pointsSpent", pointsSpent},
        {"status", "completed"},
        {"isTest", false},
        {"createdAt", createdAt}
    };
    QString historyError;
    if (!validateHistoryRow(historyEntry, historyError)) {
        releasePaidThrowReservation(reservationId);
        emit stateChanged();
        return {false, 400, historyError, {}};
    }

    const QVariantList previousHistory = history_;
    history_.push_back(historyEntry);
    if (history_.size() > kMaximumHistoryEntries) {
        history_.removeFirst();
    }
    if (!save()) {
        history_ = previousHistory;
        releasePaidThrowReservation(reservationId);
        emit stateChanged();
        return {false, 500, "persistence_failed", {}};
    }

    const QString cooldownKey = reservation.value("cooldownKey").toString();
    const int cooldownMs = reservation.value("cooldownMs").toInt();
    const QString senderKey = reservation.value("senderKey").toString();
    const int userRateLimitMs = reservation.value("userRateLimitMs").toInt();
    releasePaidThrowReservation(reservationId);
    if (cooldownMs > 0) {
        itemCooldowns_.insert(cooldownKey, now + cooldownMs);
        if (itemCooldowns_.size() > kMaximumItemCooldowns) {
            auto oldest = itemCooldowns_.begin();
            for (auto it = itemCooldowns_.begin(); it != itemCooldowns_.end(); ++it) {
                if (it.value() < oldest.value()) {
                    oldest = it;
                }
            }
            itemCooldowns_.erase(oldest);
        }
    }

    QString queueError;
    if (!enqueueEvent(event, 0, queueError)) {
        history_ = previousHistory;
        const bool rolledBack = save();
        itemCooldowns_.remove(cooldownKey);
        emit stateChanged();
        return {
            false, 409, rolledBack ? queueError : QStringLiteral("persistence_rollback_failed"), {}
        };
    }

    if (userRateLimitMs > 0) {
        userCooldowns_.insert(senderKey, now + userRateLimitMs);
        if (userCooldowns_.size() > kMaximumItemCooldowns) {
            auto oldest = userCooldowns_.begin();
            for (auto it = userCooldowns_.begin(); it != userCooldowns_.end(); ++it) {
                if (it.value() < oldest.value()) {
                    oldest = it;
                }
            }
            userCooldowns_.erase(oldest);
        }
    }
    emit stateChanged();
    const QString crossPlatformTag =
        sender.value("platform").toString() != target.value("platform").toString()
            ? QStringLiteral(" [%1->%2]")
                  .arg(sender.value("platform").toString().toUpper(),
                       target.value("platform").toString().toUpper())
            : QString();
    const QString message = QStringLiteral(
        "%1 @%2 melempar %3 ke @%4%5! (-%6 poin)")
        .arg(selectedItem.value("icon").toString())
        .arg(sender.value("username").toString())
        .arg(selectedItem.value("name").toString())
        .arg(target.value("username").toString())
        .arg(crossPlatformTag)
        .arg(pointsSpent);
    return {
        true, 200, {},
        {
            {"event", event},
            {"message", message},
            {"pointsSpent", pointsSpent},
            {"balanceAfter", senderBalanceAfter}
        }
    };
}

void ThrowablesEngine::cancelPaidThrow(const QString &reservationId)
{
    if (!pendingPaidThrows_.contains(reservationId)) {
        return;
    }
    releasePaidThrowReservation(reservationId);
    emit stateChanged();
}

void ThrowablesEngine::releasePaidThrowReservation(const QString &reservationId)
{
    const QVariantMap reservation = pendingPaidThrows_.take(reservationId);
    if (reservation.isEmpty()) {
        return;
    }
    const QString cooldownKey = reservation.value("cooldownKey").toString();
    const QString senderKey = reservation.value("senderKey").toString();
    const QString transactionId = reservation.value("transactionId").toString();
    if (pendingPaidThrowCooldowns_.value(cooldownKey) == reservationId) {
        pendingPaidThrowCooldowns_.remove(cooldownKey);
    }
    if (pendingPaidThrowUsers_.value(senderKey) == reservationId) {
        pendingPaidThrowUsers_.remove(senderKey);
    }
    if (pendingPaidThrowEvents_.value(transactionId) == reservationId) {
        pendingPaidThrowEvents_.remove(transactionId);
    }
}

ThrowablesResult ThrowablesEngine::triggerTestThrow(const QVariantMap &input)
{
    const QString itemId = input.value("itemId", "bom").toString().trimmed();
    QVariantMap selectedItem;
    for (const QVariant &entry : items_) {
        const QVariantMap candidate = entry.toMap();
        if (candidate.value("id").toString() == itemId) {
            selectedItem = candidate;
            break;
        }
    }
    if (selectedItem.isEmpty()) {
        return {false, 400, "item_not_found", {}};
    }

    const QString senderPlatform = input.value("senderPlatform", "tiktok")
                                       .toString().trimmed().toLower();
    const QString targetPlatform = input.value("targetPlatform", "youtube")
                                       .toString().trimmed().toLower();
    const QStringList platforms = {"tiktok", "youtube", "simulasi"};
    if (!platforms.contains(senderPlatform) || !platforms.contains(targetPlatform)) {
        return {false, 400, "invalid_platform", {}};
    }

    const auto cleanName = [](const QString &raw, const QString &fallback) {
        QString name = raw.trimmed();
        while (name.startsWith('@')) name.remove(0, 1);
        name.remove(QRegularExpression("[\\x00-\\x1F\\x7F<>]"));
        name = name.trimmed().left(40);
        return name.isEmpty() ? fallback : name;
    };
    const QString senderName = cleanName(
        input.value("senderName", "kakjule_tt").toString(), "kakjule_tt");
    const QString targetName = cleanName(
        input.value("targetName", "penonton_yt").toString(), "penonton_yt");
    const QString eventId = QStringLiteral("thr_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString senderId = QStringLiteral("test_%1_%2")
        .arg(senderPlatform, senderName.toLower());
    const QString targetId = QStringLiteral("test_%1_%2")
        .arg(targetPlatform, targetName.toLower());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QVariantMap event = {
        {"id", eventId},
        {"transactionId", eventId},
        {"isTest", true},
        {"sender", QVariantMap{
            {"key", senderPlatform + ":" + senderId},
            {"platform", senderPlatform},
            {"platformUserId", senderId},
            {"username", senderName},
            {"displayName", senderName},
            {"avatarUrl", QVariant()}
        }},
        {"target", QVariantMap{
            {"key", targetPlatform + ":" + targetId},
            {"platform", targetPlatform},
            {"platformUserId", targetId},
            {"username", targetName},
            {"displayName", targetName},
            {"avatarUrl", QVariant()}
        }},
        {"item", QVariantMap{
            {"id", selectedItem.value("id")},
            {"name", selectedItem.value("name")},
            {"icon", selectedItem.value("icon")},
            {"price", selectedItem.value("price")},
            {"throwAnimation", selectedItem.value("throwAnimation")},
            {"impactAnimation", selectedItem.value("impactAnimation")},
            {"soundEffect", selectedItem.value("soundEffect")},
            {"durationMs", selectedItem.value("durationMs")}
        }},
        {"pointsSpent", 0},
        {"senderBalanceAfter", QVariant()},
        {"positions", resolveThrowPair(
            senderPlatform, senderId, targetPlatform, targetId)},
        {"settingsSnapshot", QVariantMap{
            {"layoutMode", settings_.value("layoutMode")},
            {"overlayScale", settings_.value("overlayScale")},
            {"volume", settings_.value("volume")},
            {"muted", settings_.value("muted")},
            {"showSenderBadge", settings_.value("showSenderBadge")},
            {"showTargetBadge", settings_.value("showTargetBadge")}
        }},
        {"createdAt", QDateTime::fromMSecsSinceEpoch(now, QTimeZone::UTC).toString(Qt::ISODateWithMs)},
        {"timestamp", now}
    };
    const QVariantMap historyEntry = {
        {"id", eventId},
        {"transactionId", eventId},
        {"senderPlatform", senderPlatform},
        {"senderPlatformUserId", senderId},
        {"senderUsername", senderName},
        {"senderDisplayName", senderName},
        {"targetPlatform", targetPlatform},
        {"targetPlatformUserId", targetId},
        {"targetUsername", targetName},
        {"targetDisplayName", targetName},
        {"itemId", selectedItem.value("id")},
        {"itemName", selectedItem.value("name")},
        {"itemIcon", selectedItem.value("icon")},
        {"pointsSpent", 0},
        {"status", "test"},
        {"isTest", true},
        {"createdAt", event.value("createdAt")}
    };
    QString historyError;
    if (!validateHistoryRow(historyEntry, historyError)) {
        return {false, 400, historyError, {}};
    }
    const QVariantList previousHistory = history_;
    history_.push_back(historyEntry);
    if (history_.size() > kMaximumHistoryEntries) history_.removeFirst();
    if (!save()) {
        history_ = previousHistory;
        return {false, 500, "persistence_failed", {}};
    }
    emit stateChanged();
    QString queueError;
    if (!enqueueEvent(event, 2, queueError)) {
        return {false, 409, queueError, {}};
    }
    emit stateChanged();
    const QString message = QStringLiteral("%1 @%2 melempar %3 ke @%4 (tes overlay).")
        .arg(selectedItem.value("icon").toString(), senderName,
             selectedItem.value("name").toString(), targetName);
    return {true, 200, {}, {{"event", event}, {"message", message}}};
}

} // namespace jule::games
