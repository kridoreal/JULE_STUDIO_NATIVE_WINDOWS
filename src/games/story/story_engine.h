#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace jule::games {

class StoryEngine final : public QObject
{
    Q_OBJECT

public:
    explicit StoryEngine(QObject *parent = nullptr);

    bool start(
        const QString &title,
        const QString &genre,
        const QString &text);
    void stop();
    QVariantMap publicState() const;

signals:
    void stateChanged();

private:
    bool active_ = false;
    QString title_;
    QString genre_;
    QStringList sentences_;
};

} // namespace jule::games
