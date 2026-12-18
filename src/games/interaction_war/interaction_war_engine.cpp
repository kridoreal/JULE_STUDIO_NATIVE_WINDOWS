#include "interaction_war_engine.h"
#include "interaction_war_store.h"

#include <QDateTime>
#include <QMetaType>
#include <QRegularExpression>
#include <QUuid>

#include <exception>
#include <stdexcept>

namespace jule::games {
namespace {

QVariantMap defaultSettings()
{
    return {
        {"enabled", true},
        {"overlayEnabled", true},
        {"showWidgetInOverlay", false},
        {"compactOverlay", false},
        {"animationDurationMs", 3000}
    };
}

} // namespace

InteractionWarEngine::InteractionWarEngine(QObject *parent)
    : QObject(parent)
{
    costs_ = {
        {"sandal", 50}, {"tomat", 75}, {"telur", 100},
        {"bom", 200}, {"petir", 300}, {"bunga", 30},
        {"love", 25}, {"mahkota", 500}, {"shield", 100},
        {"heal", 150}, {"duel", 0}
    };
    settings_ = defaultSettings();
    settings_.insert("itemCosts", QVariantMap{
        {"sandal", 50}, {"tomat", 75}, {"telur", 100},
        {"bom", 200}, {"petir", 300}, {"bunga", 30},
        {"love", 25}, {"mahkota", 500}, {"shield", 100},
        {"heal", 150}, {"duel", 0}
    });
}

void InteractionWarEngine::setStore(InteractionWarStore *store)
{
    store_ = store;
    if (!store_) return;
    const QVariantMap saved = store_->settings();
    if (!saved.isEmpty()) {
        const InteractionWarOperation result = configureSettings(saved);
        if (!result.success) {
            throw std::runtime_error(
                result.message.toStdString());
        }
    }
}

InteractionWarOperation InteractionWarEngine::configureSettings(
    const QVariantMap &input)
{
    QVariantMap next = settings_;
    for (const QString &key : {
             QStringLiteral("enabled"),
             QStringLiteral("overlayEnabled"),
             QStringLiteral("showWidgetInOverlay"),
             QStringLiteral("compactOverlay")}) {
        if (!input.contains(key)) continue;
        if (input.value(key).metaType().id() != QMetaType::Bool) {
            return {false, "invalid_settings", "Pengaturan Interaction War tidak valid.", {}};
        }
        next.insert(key, input.value(key));
    }
    if (input.contains("animationDurationMs")) {
        bool valid = false;
        const int duration = input.value("animationDurationMs").toInt(&valid);
        if (!valid || duration < 1000 || duration > 15000) {
            return {false, "invalid_animation_duration", "Durasi animasi harus 1000–15000 ms.", {}};
        }
        next.insert("animationDurationMs", duration);
    }
    if (input.contains("itemCosts")) {
        if (!input.value("itemCosts").canConvert<QVariantMap>()) {
            return {false, "invalid_item_costs", "Biaya item tidak valid.", {}};
        }
        QVariantMap nextCosts = settings_.value("itemCosts").toMap();
        const QVariantMap inputCosts = input.value("itemCosts").toMap();
        for (auto it = inputCosts.cbegin(); it != inputCosts.cend(); ++it) {
            if (!costs_.contains(it.key())) {
                return {false, "unknown_item", "Item Interaction War tidak dikenal.", {}};
            }
            bool valid = false;
            const int cost = it.value().toInt(&valid);
            if (!valid || cost < 0 || cost > 100000) {
                return {false, "invalid_item_cost", "Biaya item harus 0–100000 poin.", {}};
            }
            nextCosts.insert(it.key(), cost);
        }
        next.insert("itemCosts", nextCosts);
    }
    if (store_) {
        try {
            store_->saveSettings(next);
        } catch (const std::exception &error) {
            emit storageError(QString::fromLocal8Bit(error.what()));
            return {false, "storage_failed", "Pengaturan Interaction War gagal disimpan.", {}};
        }
    }
    settings_ = next;
    overlayEnabled_ = settings_.value("overlayEnabled").toBool();
    const QVariantMap savedCosts = settings_.value("itemCosts").toMap();
    for (auto it = savedCosts.cbegin(); it != savedCosts.cend(); ++it) {
        costs_.insert(it.key(), it.value().toInt());
    }
    return {true, {}, "Pengaturan Interaction War tersimpan.", settings_};
}

InteractionWarOperation InteractionWarEngine::prepareCommand(
    const QString &command,
    const QString &actor,
    const QString &platform,
    const QString &platformUserId,
    const QString &eventId) const
{
    const QString cleanActor = actor.trimmed();
    if (cleanActor.isEmpty()) {
        return {false, "invalid_actor", "Actor tidak valid.", {}};
    }
    const QStringList parts = command.trimmed().split(
        QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return {false, "invalid_command", "Command tidak valid.", {}};
    }
    QString item = parts.first().toLower();
    if (item.startsWith('!')) item.remove(0, 1);
    if (!costs_.contains(item)) {
        return {false, "unknown_item", "Item Interaction War tidak dikenal.", {}};
    }
    if (!settings_.value("enabled").toBool()) {
        return {false, "disabled", "Interaction War sedang dinonaktifkan.", {}};
    }
    QString dedupeKey = eventId.trimmed();
    if (dedupeKey.isEmpty()) {
        dedupeKey = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if (seenEvents_.contains(dedupeKey) ||
        (store_ && store_->containsEvent(dedupeKey))) {
        return {false, "duplicate_event", "Event sudah diproses.", {}};
    }
    if (eventId.trimmed().isEmpty() && costs_.value(item) > 0) {
        return {false, "event_id_required", "Event berbayar memerlukan eventId stabil.", {}};
    }
    QString target;
    if (parts.size() > 1) {
        target = parts.at(1);
        while (target.startsWith('@')) target.remove(0, 1);
    }
    QVariantMap event{
        {"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"eventId", dedupeKey},
        {"type", "interaction:animation"},
        {"itemType", item},
        {"cost", costs_.value(item)},
        {"actor", cleanActor},
        {"platform", platform.trimmed().toLower()},
        {"platformUserId", platformUserId.trimmed()},
        {"targetName", target},
        {"timestamp", QDateTime::currentMSecsSinceEpoch()},
        {"durationMs", settings_.value("animationDurationMs").toInt()}
    };
    return {true, {}, "Event Interaction War siap diproses.", event};
}

InteractionWarOperation InteractionWarEngine::commitPreparedCommand(
    const QVariantMap &event)
{
    const QString eventId = event.value("eventId").toString().trimmed();
    if (eventId.isEmpty()) {
        return {false, "invalid_event", "Event Interaction War tidak valid.", {}};
    }
    if (seenEvents_.contains(eventId) ||
        (store_ && store_->containsEvent(eventId))) {
        return {false, "duplicate_event", "Event sudah diproses.", {}};
    }
    try {
        if (store_ && !store_->appendEvent(event)) {
            return {false, "duplicate_event", "Event sudah diproses.", {}};
        }
    } catch (const std::exception &error) {
        emit storageError(QString::fromLocal8Bit(error.what()));
        return {false, "storage_failed", "Event Interaction War gagal disimpan.", {}};
    }
    seenEvents_.insert(eventId);
    seenEventOrder_.enqueue(eventId);
    while (seenEventOrder_.size() > 5000) {
        seenEvents_.remove(seenEventOrder_.dequeue());
    }
    if (overlayEnabled_) emit eventOccurred(event);
    return {true, {}, "Event Interaction War diproses.", event};
}

bool InteractionWarEngine::isInteractionWarCommand(
    const QString &command) const
{
    const QStringList parts = command.trimmed().split(
        QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    QString item = parts.first().toLower();
    if (item.startsWith('!')) item.remove(0, 1);
    return costs_.contains(item);
}

InteractionWarOperation InteractionWarEngine::processCommand(
    const QString &command,
    const QString &actor,
    const QString &eventId)
{
    const auto prepared = prepareCommand(command, actor, {}, {}, eventId);
    return prepared.success ? commitPreparedCommand(prepared.event) : prepared;
}

QVariantMap InteractionWarEngine::publicState() const
{
    return settings_;
}

QVariantList InteractionWarEngine::history(int limit) const
{
    return store_ ? store_->history(limit) : QVariantList{};
}

} // namespace jule::games
