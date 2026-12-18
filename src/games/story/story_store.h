#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

class StoryStore final
{
public:
    explicit StoryStore(QString filePath);

    QString save(
        const QString &title,
        const QString &genre,
        const QString &text);
    QVariantList list(int limit = 50) const;
    QVariantMap load(const QString &storyId) const;

private:
    QString filePath_;
};

} // namespace jule::games
