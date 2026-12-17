#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

struct ThrowablesResult
{
    bool success = false;
    int statusCode = 400;
    QString reason;
    QVariantMap value;
};

class ThrowablesEngine final : public QObject
{
    Q_OBJECT

public:
    explicit ThrowablesEngine(QString filePath, QObject *parent = nullptr);

    QVariantMap publicState() const;
    QVariantList listItems(bool enabledOnly = false) const;
    QVariantMap settings() const;
    QString storageError() const;

    ThrowablesResult createItem(const QVariantMap &input);
    ThrowablesResult updateItem(const QString &id, const QVariantMap &input);
    ThrowablesResult deleteItem(const QString &id);
    ThrowablesResult resetItems();
    ThrowablesResult saveSettings(const QVariantMap &patch);
    ThrowablesResult triggerTestThrow(const QVariantMap &input);

signals:
    void stateChanged();
    void settingsChanged(const QVariantMap &settings);
    void eventDispatched(const QVariantMap &event);
    void persistenceError(const QString &message);

private:
    bool load();
    bool save();
    QVariantMap validateItem(const QVariantMap &input, const QVariantMap *existing,
                             QString &reason) const;
    bool persistMutation();

    QString filePath_;
    QVariantList items_;
    QVariantMap settings_;
    QString storageError_;
    quint64 processedCount_ = 0;
};

} // namespace jule::games
