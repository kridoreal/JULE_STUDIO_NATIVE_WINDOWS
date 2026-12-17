#include "interaction_war_engine.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QUuid>

namespace jule::games {

InteractionWarEngine::InteractionWarEngine(QObject *parent)
    : QObject(parent)
{
    costs_ = {
        {"sandal", 50}, {"tomat", 75}, {"telur", 100},
        {"bom", 200}, {"petir", 300}, {"bunga", 30},
        {"love", 25}, {"mahkota", 500}, {"shield", 100},
        {"heal", 150}, {"duel", 0}
    };
}

InteractionWarOperation InteractionWarEngine::processCommand(
    const QString &command,
    const QString &actor,
    const QString &eventId)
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
    const QString dedupeKey = eventId.trimmed().isEmpty()
        ? QUuid::createUuid().toString(QUuid::WithoutBraces)
        : eventId.trimmed();
    if (seenEvents_.contains(dedupeKey)) {
        return {false, "duplicate_event", "Event sudah diproses.", {}};
    }
    seenEvents_.insert(dedupeKey);
    if (seenEvents_.size() > 5000) seenEvents_.clear();

    QString target;
    if (parts.size() > 1) {
        target = parts.at(1);
        while (target.startsWith('@')) target.remove(0, 1);
    }
    QVariantMap event{
        {"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"type", "interaction:animation"},
        {"itemType", item},
        {"cost", costs_.value(item)},
        {"actor", cleanActor},
        {"targetName", target},
        {"timestamp", QDateTime::currentMSecsSinceEpoch()},
        {"durationMs", 3000}
    };
    emit eventOccurred(event);
    return {true, {}, "Event Interaction War diproses.", event};
}

QVariantMap InteractionWarEngine::publicState() const
{
    QVariantMap costs;
    for (auto it = costs_.constBegin(); it != costs_.constEnd(); ++it) {
        costs.insert(it.key(), it.value());
    }
    return {
        {"enabled", true},
        {"overlayEnabled", true},
        {"animationDurationMs", 3000},
        {"itemCosts", costs}
    };
}

} // namespace jule::games
