#include "story_store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QUuid>

#include <stdexcept>
#include <utility>

namespace jule::games {
namespace {

constexpr int kSchemaVersion = 1;
constexpr qsizetype kMaximumFileBytes = 8 * 1024 * 1024;
constexpr qsizetype kMaximumStories = 200;
constexpr qsizetype kMaximumStoryTextLength = 200000;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

QJsonArray readStories(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) return {};

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) ||
        file.size() <= 0 || file.size() > kMaximumFileBytes) {
        fail("Story storage could not be read or has an invalid size.");
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail("Story storage is not valid JSON.");
    }
    const QJsonObject root = document.object();
    const QJsonValue storiesValue = root.value("stories");
    if (root.value("schemaVersion").toInt(-1) != kSchemaVersion ||
        !storiesValue.isArray() ||
        storiesValue.toArray().size() > kMaximumStories) {
        fail("Story storage schema is not supported.");
    }

    for (const QJsonValue &value : storiesValue.toArray()) {
        if (!value.isObject()) fail("Story record is invalid.");
        const QJsonObject story = value.toObject();
        if (!story.value("id").isString() ||
            story.value("id").toString().isEmpty() ||
            !story.value("title").isString() ||
            !story.value("genre").isString() ||
            !story.value("text").isString() ||
            story.value("text").toString().size() > kMaximumStoryTextLength ||
            !story.value("createdAt").isString() ||
            !QDateTime::fromString(
                 story.value("createdAt").toString(), Qt::ISODateWithMs).isValid()) {
            fail("Story record contains invalid fields.");
        }
    }
    return storiesValue.toArray();
}

void writeStories(const QString &filePath, const QJsonArray &stories)
{
    if (!QDir().mkpath(QFileInfo(filePath).absolutePath())) {
        fail("Could not create the story storage directory.");
    }
    const QByteArray contents = QJsonDocument(QJsonObject{
        {"schemaVersion", kSchemaVersion},
        {"stories", stories}
    }).toJson(QJsonDocument::Compact);
    if (contents.size() > kMaximumFileBytes) {
        fail("Story storage exceeds the supported size.");
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open story storage for writing.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write complete story storage.");
    }
    if (!file.commit()) fail("Could not atomically save story storage.");
}

} // namespace

StoryStore::StoryStore(QString filePath)
    : filePath_(std::move(filePath))
{
    if (filePath_.isEmpty() || !QFileInfo(filePath_).isAbsolute()) {
        fail("Story storage requires an absolute file path.");
    }
}

QString StoryStore::save(
    const QString &rawTitle,
    const QString &rawGenre,
    const QString &rawText)
{
    const QString title = rawTitle.trimmed();
    const QString genre = rawGenre.trimmed();
    const QString text = rawText.trimmed();
    if (title.isEmpty() || title.size() > 200 ||
        genre.size() > 80 || text.isEmpty() ||
        text.size() > kMaximumStoryTextLength) {
        fail("Story content is invalid or exceeds supported limits.");
    }

    QJsonArray stories = readStories(filePath_);
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    stories.push_back(QJsonObject{
        {"id", id},
        {"title", title},
        {"genre", genre},
        {"text", text},
        {"createdAt", QDateTime::currentDateTimeUtc()
                          .toString(Qt::ISODateWithMs)}
    });
    while (stories.size() > kMaximumStories) stories.removeAt(0);
    writeStories(filePath_, stories);
    return id;
}

QVariantList StoryStore::list(int limit) const
{
    if (limit < 1 || limit > 200) fail("Story list limit is invalid.");
    QJsonArray stories = readStories(filePath_);
    QVariantList result;
    const qsizetype first = qMax<qsizetype>(0, stories.size() - limit);
    for (qsizetype index = stories.size(); index > first; --index) {
        const QJsonObject story = stories.at(index - 1).toObject();
        result.push_back(QVariantMap{
            {"id", story.value("id").toString()},
            {"title", story.value("title").toString()},
            {"genre", story.value("genre").toString()},
            {"createdAt", story.value("createdAt").toString()}
        });
    }
    return result;
}

QVariantMap StoryStore::load(const QString &storyId) const
{
    const QString id = storyId.trimmed();
    if (id.isEmpty() || id.size() > 64) return {};
    const QJsonArray stories = readStories(filePath_);
    for (const QJsonValue &value : stories) {
        const QJsonObject story = value.toObject();
        if (story.value("id").toString() == id) {
            return {
                {"id", id},
                {"title", story.value("title").toString()},
                {"genre", story.value("genre").toString()},
                {"text", story.value("text").toString()},
                {"createdAt", story.value("createdAt").toString()}
            };
        }
    }
    return {};
}

} // namespace jule::games
