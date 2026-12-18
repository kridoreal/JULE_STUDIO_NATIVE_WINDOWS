#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QVariantMap>

namespace jule::games {

class StoryGenerator final : public QObject
{
    Q_OBJECT

public:
    explicit StoryGenerator(QObject *parent = nullptr);

    bool generate(
        const QString &topic,
        const QString &apiKey,
        const QString &model);
    bool isRunning() const;
    static QVariantMap parseResponse(const QByteArray &responseBody);

signals:
    void generated(const QVariantMap &story);
    void failed(const QString &message);
    void runningChanged(bool running);

private:
    QNetworkAccessManager networkAccessManager_;
    QNetworkReply *reply_ = nullptr;
};

} // namespace jule::games
