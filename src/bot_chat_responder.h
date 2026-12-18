#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>

class QNetworkReply;

namespace jule {

class BotChatResponder final : public QObject
{
    Q_OBJECT

public:
    explicit BotChatResponder(QObject *parent = nullptr);

    void setEnabled(bool enabled);
    void setCredentials(const QString &apiKey, const QString &model);
    bool submit(
        const QString &platform,
        const QString &userId,
        const QString &userName,
        const QString &message,
        const QString &eventId);

    static bool shouldRespond(const QString &message);
    static QString parseResponse(const QByteArray &responseBody);
    static QString fallbackResponse(
        const QString &userName,
        const QString &message);

signals:
    void replyReady(
        const QString &platform,
        const QString &eventId,
        const QString &userName,
        const QString &message);
    void requestFailed(const QString &message);

private:
    struct PendingRequest
    {
        QString platform;
        QString eventId;
        QString userName;
        QString userId;
        QString originalMessage;
        quint64 generation = 0;
    };

    void finishReply(
        QNetworkReply *reply,
        const PendingRequest &pending);

    QNetworkAccessManager networkAccessManager_;
    QHash<QNetworkReply *, PendingRequest> pendingRequests_;
    QSet<QString> usersInFlight_;
    QHash<QString, qint64> lastResponseAt_;
    QString apiKey_;
    QString model_;
    quint64 generation_ = 0;
    bool enabled_ = false;
};

} // namespace jule
