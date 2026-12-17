#pragma once

#include "credential_store.h"
#include "hosted_api_configuration.h"

#include <QDateTime>
#include <QJsonValue>
#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <functional>

class QNetworkAccessManager;
class QUrlQuery;

namespace jule {

class HostedCloudClient final : public QObject
{
    Q_OBJECT

public:
    using PointOperationCallback =
        std::function<void(bool requestSucceeded, QVariantMap result, QString errorMessage)>;

    HostedCloudClient(
        const HostedApiConfiguration &configuration,
        CredentialStore &credentialStore,
        QObject *parent = nullptr);

    QString statusMessage() const;
    bool isAuthenticated() const;
    bool isBusy() const;
    QVariantMap user() const;

    void restoreSession();
    void login(const QString &username, const QString &password);
    void logout();
    void changePassword(const QString &currentPassword, const QString &newPassword);
    void loadLeaderboard(int limit = 10);
    void getPoints(const QVariantMap &identity, PointOperationCallback callback);
    void applyPoints(const QVariantMap &transaction, PointOperationCallback callback);
    void applyPointsBatch(
        const QVariantList &transactions,
        PointOperationCallback callback);

signals:
    void statusChanged(const QString &message);
    void sessionChanged(const QVariantMap &user);
    void busyChanged(bool busy);
    void leaderboardLoaded(const QVariantList &entries);

private:
    struct Response
    {
        bool success = false;
        int status = 0;
        QString code;
        QString message;
        QJsonValue data;
    };

    using ResponseHandler = std::function<void(const Response &)>;
    using RefreshHandler = std::function<void(bool)>;

    void send(
        const QString &method,
        const QString &path,
        const QJsonObject &body,
        const QString &accessToken,
        const QUrlQuery &query,
        ResponseHandler handler);
    void requestAuthenticated(
        const QString &method,
        const QString &path,
        const QJsonObject &body,
        const QUrlQuery &query,
        ResponseHandler handler);
    void sendPointsTransaction(
        const QJsonObject &body,
        PointOperationCallback callback,
        int attempt);
    void sendPointsBatch(
        const QJsonObject &body,
        PointOperationCallback callback,
        int attempt);
    void finishPointsTransaction(
        const Response &response,
        PointOperationCallback callback);
    void finishPointsBatch(
        const Response &response,
        PointOperationCallback callback);
    void refreshSession(RefreshHandler handler);
    void finishRefresh(bool success, const Response &response);
    void storeSession(const QJsonObject &session);
    void clearSession();
    void invalidateSession();
    void setStatus(const QString &message);
    void setBusy(bool busy);
    QString errorMessage(const Response &response) const;
    static QJsonObject validatedSession(const QJsonObject &input);
    static QDateTime parseTimestamp(const QString &value);
    static bool isValidLogin(const QString &username, const QString &password);

    const HostedApiConfiguration &configuration_;
    CredentialStore &credentialStore_;
    QNetworkAccessManager *networkAccessManager_ = nullptr;
    QJsonObject session_;
    QString statusMessage_;
    QVector<RefreshHandler> refreshHandlers_;
    bool refreshing_ = false;
    bool busy_ = false;
    bool restored_ = false;
};

} // namespace jule
