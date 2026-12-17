#include "story_engine.h"

#include <QRegularExpression>

namespace jule::games {

StoryEngine::StoryEngine(QObject *parent)
    : QObject(parent)
{
}

bool StoryEngine::start(
    const QString &title,
    const QString &genre,
    const QString &text)
{
    if (text.trimmed().isEmpty()) return false;
    title_ = title.trimmed();
    genre_ = genre.trimmed();
    sentences_ = text.trimmed().split(
        QRegularExpression("(?<=[.!?])\\s+"),
        Qt::SkipEmptyParts);
    active_ = true;
    emit stateChanged();
    return true;
}

void StoryEngine::stop()
{
    active_ = false;
    sentences_.clear();
    emit stateChanged();
}

QVariantMap StoryEngine::publicState() const
{
    QStringList sentences = sentences_;
    if (sentences.size() > 20) sentences = sentences.mid(0, 20);
    return {
        {"active", active_},
        {"type", active_ ? "reading" : "idle"},
        {"title", title_},
        {"genre", genre_},
        {"sentences", sentences},
        {"totalSentences", sentences_.size()}
    };
}

} // namespace jule::games
