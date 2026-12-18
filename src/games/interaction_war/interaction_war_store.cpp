#include "interaction_war_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <stdexcept>
#include <utility>

namespace jule::games {
namespace {

constexpr int kSchemaVersion = 1;
constexpr qsizetype kMaximumFileBytes = 4 * 1024 * 1024;
constexpr qsizetype kMaximumEvents = 500;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

QJsonObject readStore(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        return QJsonObject{
            {"schemaVersion", kSchemaVersion},
            {"settings", QJsonObject{}},
            {"events", QJsonArray{}}
        };
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) ||
        file.size() <= 0 || file.size() > kMaximumFileBytes) {
        fail("Interaction War storage could not be read or has an invalid size.");
    }
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail("Interaction War storage is not valid JSON.");
    }
    const QJsonObject root = document.object();
    if (root.value("schemaVersion").toInt(-1) != kSchemaVersion ||
        !root.value("settings").isObject() ||
        !root.value("events").isArray() ||
        root.value("events").toArray().size() > kMaximumEvents) {
        fail("Interaction War storage schema is not supported.");
    }
    for (const QJsonValue &value : root.value("events").toArray()) {
        if (!value.isObject() ||
            !value.toObject().value("id").isString() ||
            !value.toObject().value("eventId").isString() ||
            value.toObject().value("eventId").toString().isEmpty()) {
            fail("Interaction War history contains an invalid event.");
        }
    }
    return root;
}

void writeStore(const QString &filePath, const QJsonObject &root)
{
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath())) {
        fail("Could not create the Interaction War storage directory.");
    }
    const QByteArray contents = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (contents.size() > kMaximumFileBytes) {
        fail("Interaction War storage exceeds the supported size.");
    }
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open Interaction War storage for writing.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write complete Interaction War storage.");
    }
    if (!file.commit()) {
        fail("Could not atomically save Interaction War storage.");
    }
}

} // namespace

InteractionWarStore::InteractionWarStore(QString filePath)
    : filePath_(std::move(filePath))
{
    if (filePath_.isEmpty() || !QFileInfo(filePath_).isAbsolute()) {
        fail("Interaction War storage requires an absolute file path.");
    }
}

QVariantMap InteractionWarStore::settings() const
{
    return readStore(filePath_).value("settings").toObject().toVariantMap();
}

void InteractionWarStore::saveSettings(const QVariantMap &settings)
{
    QJsonObject root = readStore(filePath_);
    root.insert("settings", QJsonObject::fromVariantMap(settings));
    writeStore(filePath_, root);
}

bool InteractionWarStore::containsEvent(const QString &eventId) const
{
    const QString id = eventId.trimmed();
    if (id.isEmpty()) return false;
    for (const QJsonValue &value : readStore(filePath_).value("events").toArray()) {
        if (value.toObject().value("eventId").toString() == id) return true;
    }
    return false;
}

bool InteractionWarStore::appendEvent(const QVariantMap &event)
{
    const QString eventId = event.value("eventId").toString().trimmed();
    if (eventId.isEmpty() || event.value("id").toString().isEmpty()) {
        fail("Interaction War event requires stable identifiers.");
    }
    QJsonObject root = readStore(filePath_);
    QJsonArray events = root.value("events").toArray();
    for (const QJsonValue &value : events) {
        if (value.toObject().value("eventId").toString() == eventId) {
            return false;
        }
    }
    events.push_back(QJsonObject::fromVariantMap(event));
    while (events.size() > kMaximumEvents) events.removeAt(0);
    root.insert("events", events);
    writeStore(filePath_, root);
    return true;
}

QVariantList InteractionWarStore::history(int limit) const
{
    if (limit < 1 || limit > kMaximumEvents) {
        fail("Interaction War history limit is invalid.");
    }
    const QJsonArray events = readStore(filePath_).value("events").toArray();
    QVariantList result;
    const qsizetype first = qMax<qsizetype>(0, events.size() - limit);
    for (qsizetype index = events.size(); index > first; --index) {
        result.push_back(events.at(index - 1).toObject().toVariantMap());
    }
    return result;
}

} // namespace jule::games
