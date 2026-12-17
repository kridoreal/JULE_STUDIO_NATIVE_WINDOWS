#include "hosted_cloud_client.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaType>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <cmath>
#include <limits>
#include <utility>

namespace jule {
namespace {

constexpr int kRequestTimeoutMs = 30000;
constexpr qint64 kRefreshBeforeExpiryMs = 60000;

bool validOpaqueToken(const QString &token)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{43}$"));
    return pattern.match(token).hasMatch();
}

QVariantMap userToVariantMap(const QJsonObject &user)
{
    return {
        {QStringLiteral("id"), user.value(QStringLiteral("id")).toString()},
        {QStringLiteral("username"), user.value(QStringLiteral("username")).toString()},
        {QStringLiteral("role"), user.value(QStringLiteral("role")).toString()},
        {QStringLiteral("tenantReady"), user.value(QStringLiteral("tenantReady")).toBool()},
        {QStringLiteral("requiresPasswordReset"),
         user.value(QStringLiteral("requiresPasswordReset")).toBool()}
    };
}

bool platformIdentityBody(
    const QVariantMap &identity,
    QJsonObject &body,
    QString &errorMessage)
{
    const QString platform = identity.value(QStringLiteral("platform")).toString()
                                 .trimmed().toLower();
    const QString platformUserId =
        identity.value(QStringLiteral("platformUserId")).toString().trimmed();
    const QString username =
        identity.value(QStringLiteral("username")).toString().trimmed();
    const QString displayName =
        identity.value(QStringLiteral("displayName"), username).toString().trimmed();
    static const QRegularExpression controls(QStringLiteral("[\\x00-\\x1F\\x7F]"));
    if ((platform != QStringLiteral("tiktok") &&
         platform != QStringLiteral("youtube") &&
         platform != QStringLiteral("simulasi")) ||
        platformUserId.isEmpty() || platformUserId.size() > 256 ||
        username.isEmpty() || username.size() > 128 ||
        displayName.size() > 128 ||
        controls.match(platformUserId).hasMatch() ||
        controls.match(username).hasMatch() ||
        controls.match(displayName).hasMatch()) {
        errorMessage = QStringLiteral("Identitas akun platform tidak valid untuk JULE Cloud.");
        return false;
    }

    body = {
        {QStringLiteral("platform"), platform},
        {QStringLiteral("platformUserId"), platformUserId},
        {QStringLiteral("username"), username},
        {QStringLiteral("displayName"), displayName}
    };
    return true;
}

bool readSafeInteger(const QJsonValue &value, qint64 &result)
{
    constexpr double maximumSafeInteger = 9007199254740991.0;
    if (value.isString()) {
        bool ok = false;
        const qint64 parsed = value.toString().toLongLong(&ok);
        if (!ok || std::abs(static_cast<double>(parsed)) > maximumSafeInteger) {
            return false;
        }
        result = parsed;
        return true;
    }
    if (!value.isDouble()) {
        return false;
    }
    const double parsed = value.toDouble();
    if (!std::isfinite(parsed) || std::floor(parsed) != parsed ||
        std::abs(parsed) > maximumSafeInteger) {
        return false;
    }
    result = static_cast<qint64>(parsed);
    return true;
}

} // namespace

HostedCloudClient::HostedCloudClient(
    const HostedApiConfiguration &configuration,
    CredentialStore &credentialStore,
    QObject *parent)
    : QObject(parent),
      configuration_(configuration),
      credentialStore_(credentialStore),
      networkAccessManager_(new QNetworkAccessManager(this))
{
}

QString HostedCloudClient::statusMessage() const
{
    return statusMessage_;
}

bool HostedCloudClient::isAuthenticated() const
{
    return !session_.isEmpty();
}

bool HostedCloudClient::isBusy() const
{
    return busy_;
}

QVariantMap HostedCloudClient::user() const
{
    if (session_.isEmpty()) {
        return {};
    }
    return userToVariantMap(session_.value(QStringLiteral("user")).toObject());
}

void HostedCloudClient::restoreSession()
{
    if (restored_) {
        return;
    }
    restored_ = true;
    if (configuration_.state() != HostedApiConfiguration::State::Ready) {
        setStatus(configuration_.message());
        return;
    }
    if (!credentialStore_.isAvailable()) {
        setStatus(QStringLiteral(
            "Windows Credential Manager tidak tersedia; login cloud dinonaktifkan."));
        return;
    }

    try {
        const auto stored = credentialStore_.read(CredentialId::JuleCloudSession);
        if (!stored) {
            setStatus(QStringLiteral("Belum masuk ke JULE Cloud."));
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(stored->toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            clearSession();
            setStatus(QStringLiteral(
                "Data sesi cloud tersimpan rusak dan telah dihapus. Silakan masuk kembali."));
            return;
        }
        session_ = validatedSession(document.object());
        if (session_.isEmpty()) {
            clearSession();
            setStatus(QStringLiteral(
                "Data sesi cloud tersimpan tidak valid dan telah dihapus. Silakan masuk kembali."));
            return;
        }
        emit sessionChanged(user());
    } catch (const std::exception &) {
        setStatus(QStringLiteral(
            "Sesi JULE Cloud tidak dapat dibaca dari Windows Credential Manager."));
        return;
    }

    setBusy(true);
    const QDateTime accessExpiry =
        parseTimestamp(session_.value(QStringLiteral("accessExpiresAt")).toString());
    if (accessExpiry <= QDateTime::currentDateTimeUtc().addMSecs(kRefreshBeforeExpiryMs)) {
        refreshSession([this](bool refreshed) {
            if (refreshed) {
                setStatus(QStringLiteral("Sesi JULE Cloud dipulihkan."));
            } else {
                setStatus(QStringLiteral(
                    "Sesi cloud tersimpan tidak dapat diperbarui. Periksa koneksi atau masuk kembali."));
            }
            setBusy(false);
        });
        return;
    }

    send(
        QStringLiteral("GET"),
        QStringLiteral("/v1/auth/session"),
        {},
        session_.value(QStringLiteral("accessToken")).toString(),
        {},
        [this](const Response &response) {
            if (response.success && response.data.isObject()) {
                QJsonObject session = session_;
                session.insert(QStringLiteral("user"),
                               response.data.toObject().value(QStringLiteral("user")));
                const QJsonObject validated = validatedSession(session);
                if (validated.isEmpty()) {
                    invalidateSession();
                    setStatus(QStringLiteral(
                        "JULE Cloud mengembalikan identitas sesi yang tidak valid."));
                } else {
                    try {
                        storeSession(validated);
                        session_ = validated;
                        emit sessionChanged(user());
                        setStatus(QStringLiteral("Sesi JULE Cloud dipulihkan."));
                    } catch (const std::exception &) {
                        session_ = QJsonObject{};
                        emit sessionChanged({});
                        setStatus(QStringLiteral(
                            "Sesi cloud terverifikasi, tetapi tidak dapat disimpan dengan aman."));
                    }
                }
            } else if (response.status == 401) {
                invalidateSession();
                setStatus(QStringLiteral(
                    "Sesi JULE Cloud telah berakhir. Silakan masuk kembali."));
            } else {
                setStatus(errorMessage(response));
            }
            setBusy(false);
        });
}

void HostedCloudClient::login(const QString &username, const QString &password)
{
    if (busy_) {
        setStatus(QStringLiteral("Tunggu operasi JULE Cloud yang sedang berjalan."));
        return;
    }
    if (!session_.isEmpty()) {
        setStatus(QStringLiteral("Sesi JULE Cloud sudah aktif. Keluar sebelum masuk dengan akun lain."));
        return;
    }
    if (configuration_.state() != HostedApiConfiguration::State::Ready) {
        setStatus(configuration_.message());
        return;
    }
    if (!isValidLogin(username, password)) {
        setStatus(QStringLiteral(
            "Username atau kata sandi tidak memenuhi format login JULE Cloud."));
        return;
    }
    if (!credentialStore_.isAvailable()) {
        setStatus(QStringLiteral(
            "Windows Credential Manager tidak tersedia; sesi login tidak dapat disimpan."));
        return;
    }

    setBusy(true);
    send(
        QStringLiteral("POST"),
        QStringLiteral("/v1/auth/login"),
        {
            {QStringLiteral("username"), username.trimmed().toLower()},
            {QStringLiteral("password"), password}
        },
        {},
        {},
        [this](const Response &response) {
            if (!response.success || !response.data.isObject()) {
                setStatus(errorMessage(response));
                setBusy(false);
                return;
            }
            const QJsonObject session = validatedSession(response.data.toObject());
            if (session.isEmpty()) {
                setStatus(QStringLiteral(
                    "Respons login JULE Cloud tidak memuat sesi yang valid."));
                setBusy(false);
                return;
            }
            try {
                storeSession(session);
                session_ = session;
                emit sessionChanged(user());
                if (session_.value(QStringLiteral("user")).toObject()
                        .value(QStringLiteral("requiresPasswordReset")).toBool()) {
                    setStatus(QStringLiteral(
                        "Login berhasil. Kata sandi sementara harus diganti sebelum memakai layanan cloud."));
                } else {
                    setStatus(QStringLiteral("Berhasil masuk sebagai %1 (%2).")
                        .arg(user().value(QStringLiteral("username")).toString(),
                             user().value(QStringLiteral("role")).toString()));
                }
            } catch (const std::exception &) {
                session_ = QJsonObject{};
                emit sessionChanged({});
                setStatus(QStringLiteral(
                    "Login berhasil, tetapi sesi tidak dapat disimpan dengan aman. Tidak ada sesi lokal yang dipertahankan."));
                send(
                    QStringLiteral("POST"),
                    QStringLiteral("/v1/auth/logout"),
                    {{QStringLiteral("refreshToken"),
                      response.data.toObject().value(QStringLiteral("refreshToken")).toString()}},
                    response.data.toObject().value(QStringLiteral("accessToken")).toString(),
                    {},
                    [](const Response &) {});
            }
            setBusy(false);
        });
}

void HostedCloudClient::logout()
{
    if (busy_) {
        setStatus(QStringLiteral("Tunggu operasi JULE Cloud yang sedang berjalan."));
        return;
    }
    if (session_.isEmpty()) {
        setStatus(QStringLiteral("Tidak ada sesi JULE Cloud yang aktif."));
        return;
    }

    const QJsonObject oldSession = session_;
    try {
        clearSession();
    } catch (const std::exception &) {
        setStatus(QStringLiteral(
            "Logout dibatalkan karena sesi tidak dapat dihapus dari Windows Credential Manager."));
        return;
    }
    session_ = QJsonObject{};
    emit sessionChanged({});
    setBusy(true);
    send(
        QStringLiteral("POST"),
        QStringLiteral("/v1/auth/logout"),
        {{QStringLiteral("refreshToken"),
          oldSession.value(QStringLiteral("refreshToken")).toString()}},
        oldSession.value(QStringLiteral("accessToken")).toString(),
        {},
        [this](const Response &response) {
            setStatus(response.success
                ? QStringLiteral("Sesi JULE Cloud telah ditutup.")
                : QStringLiteral(
                    "Logout lokal selesai, tetapi server belum mengonfirmasi pencabutan sesi."));
            setBusy(false);
        });
}

void HostedCloudClient::changePassword(
    const QString &currentPassword,
    const QString &newPassword)
{
    if (busy_) {
        setStatus(QStringLiteral("Tunggu operasi JULE Cloud yang sedang berjalan."));
        return;
    }
    if (currentPassword.isEmpty() ||
        currentPassword.size() > 128 ||
        currentPassword.toUtf8().size() > 512 ||
        newPassword.size() < 6 || newPassword.size() > 128 ||
        newPassword.toUtf8().size() > 512) {
        setStatus(QStringLiteral(
            "Kata sandi saat ini wajib diisi; kata sandi baru harus berisi 6-128 karakter."));
        return;
    }

    setBusy(true);
    requestAuthenticated(
        QStringLiteral("POST"),
        QStringLiteral("/v1/auth/password/change"),
        {
            {QStringLiteral("currentPassword"), currentPassword},
            {QStringLiteral("newPassword"), newPassword}
        },
        {},
        [this](const Response &response) {
            if (!response.success) {
                setStatus(errorMessage(response));
                setBusy(false);
                return;
            }
            try {
                clearSession();
                session_ = QJsonObject{};
                emit sessionChanged({});
                setStatus(QStringLiteral(
                    "Kata sandi berubah. Silakan masuk kembali dengan kata sandi baru."));
            } catch (const std::exception &) {
                session_ = QJsonObject{};
                emit sessionChanged({});
                setStatus(QStringLiteral(
                    "Kata sandi berubah, tetapi sesi lokal tidak dapat dihapus. Hapus sesi dari Credential Manager lalu masuk kembali."));
            }
            setBusy(false);
        });
}

void HostedCloudClient::loadLeaderboard(int limit)
{
    if (busy_) {
        setStatus(QStringLiteral("Tunggu operasi JULE Cloud yang sedang berjalan."));
        return;
    }
    if (limit < 1 || limit > 100) {
        setStatus(QStringLiteral("Jumlah leaderboard harus antara 1 dan 100."));
        return;
    }

    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), QString::number(limit));
    setBusy(true);
    requestAuthenticated(
        QStringLiteral("GET"),
        QStringLiteral("/v1/leaderboard"),
        {},
        query,
        [this](const Response &response) {
            if (!response.success || !response.data.isArray()) {
                setStatus(response.success
                    ? QStringLiteral("Respons leaderboard JULE Cloud tidak valid.")
                    : errorMessage(response));
                setBusy(false);
                return;
            }
            emit leaderboardLoaded(response.data.toArray().toVariantList());
            setStatus(QStringLiteral("Leaderboard JULE Cloud diperbarui."));
            setBusy(false);
        });
}

void HostedCloudClient::getPoints(
    const QVariantMap &identity,
    PointOperationCallback callback)
{
    QJsonObject body;
    QString validationError;
    if (!platformIdentityBody(identity, body, validationError)) {
        callback(false, {}, validationError);
        return;
    }

    requestAuthenticated(
        QStringLiteral("POST"),
        QStringLiteral("/v1/platform-accounts/ensure"),
        body,
        {},
        [this, callback = std::move(callback)](const Response &response) mutable {
            if (!response.success) {
                callback(false, {}, errorMessage(response));
                return;
            }
            if (!response.data.isArray() || response.data.toArray().isEmpty() ||
                !response.data.toArray().first().isObject()) {
                callback(false, {}, QStringLiteral(
                    "Respons saldo JULE Cloud tidak valid."));
                return;
            }

            const QJsonObject row = response.data.toArray().first().toObject();
            qint64 points = 0;
            qint64 level = 0;
            if (!readSafeInteger(row.value(QStringLiteral("balance")), points) ||
                !readSafeInteger(row.value(QStringLiteral("level")), level) ||
                points < 0 || level < 1 ||
                level > std::numeric_limits<int>::max()) {
                callback(false, {}, QStringLiteral(
                    "Respons saldo JULE Cloud memuat nilai yang tidak valid."));
                return;
            }
            callback(true, {
                {QStringLiteral("profileId"), row.value(QStringLiteral("profile_id")).toString()},
                {QStringLiteral("platform"), row.value(QStringLiteral("platform")).toString()},
                {QStringLiteral("platformUserId"),
                 row.value(QStringLiteral("platform_user_id")).toString()},
                {QStringLiteral("username"), row.value(QStringLiteral("username")).toString()},
                {QStringLiteral("displayName"),
                 row.value(QStringLiteral("display_name")).toString()},
                {QStringLiteral("points"), points},
                {QStringLiteral("level"), static_cast<int>(level)}
            }, {});
        });
}

void HostedCloudClient::applyPoints(
    const QVariantMap &transaction,
    PointOperationCallback callback)
{
    QJsonObject body;
    QString validationError;
    if (!platformIdentityBody(transaction, body, validationError)) {
        callback(false, {}, validationError);
        return;
    }

    const QVariant amountValue = transaction.value(QStringLiteral("amount"));
    bool amountOk = false;
    bool amountNumberOk = false;
    const qlonglong amount = amountValue.toLongLong(&amountOk);
    const double amountNumber = amountValue.toDouble(&amountNumberOk);
    const QString source = transaction.value(QStringLiteral("source")).toString().trimmed();
    const QString description =
        transaction.value(QStringLiteral("description")).toString().trimmed();
    const QString idempotencyKey =
        transaction.value(QStringLiteral("idempotencyKey")).toString().trimmed();
    const QString eventId = transaction.value(QStringLiteral("eventId")).toString().trimmed();
    if (!amountOk || !amountNumberOk ||
        amountValue.metaType().id() == QMetaType::Bool ||
        !std::isfinite(amountNumber) ||
        amountNumber != static_cast<double>(amount) ||
        amount == 0 || std::abs(static_cast<double>(amount)) > 1000000000.0 ||
        source.isEmpty() || source.size() > 64 ||
        description.size() > 512 ||
        idempotencyKey.isEmpty() || idempotencyKey.size() > 200 ||
        eventId.size() > 200) {
        callback(false, {}, QStringLiteral("Transaksi poin tidak valid."));
        return;
    }

    body.insert(QStringLiteral("amount"), static_cast<double>(amount));
    body.insert(QStringLiteral("source"), source);
    body.insert(QStringLiteral("description"), description);
    body.insert(QStringLiteral("idempotencyKey"), idempotencyKey);
    body.insert(QStringLiteral("eventId"), eventId.isEmpty()
        ? QJsonValue(QJsonValue::Null)
        : QJsonValue(eventId));
    const QVariantMap metadata =
        transaction.value(QStringLiteral("metadata")).toMap();
    body.insert(QStringLiteral("metadata"), QJsonObject::fromVariantMap(metadata));

    sendPointsTransaction(body, std::move(callback), 0);
}

void HostedCloudClient::applyPointsBatch(
    const QVariantList &transactions,
    PointOperationCallback callback)
{
    if (transactions.isEmpty() || transactions.size() > 50) {
        callback(false, {}, QStringLiteral(
            "Batch transaksi poin harus berisi 1–50 transaksi."));
        return;
    }

    QJsonArray transactionArray;
    for (const QVariant &entry : transactions) {
        const QVariantMap transaction = entry.toMap();
        QJsonObject body;
        QString validationError;
        if (!platformIdentityBody(transaction, body, validationError)) {
            callback(false, {}, validationError);
            return;
        }

        const QVariant amountValue = transaction.value(QStringLiteral("amount"));
        bool amountOk = false;
        bool amountNumberOk = false;
        const qlonglong amount = amountValue.toLongLong(&amountOk);
        const double amountNumber = amountValue.toDouble(&amountNumberOk);
        const QString source =
            transaction.value(QStringLiteral("source")).toString().trimmed();
        const QString description =
            transaction.value(QStringLiteral("description")).toString().trimmed();
        const QString idempotencyKey =
            transaction.value(QStringLiteral("idempotencyKey")).toString().trimmed();
        const QString eventId =
            transaction.value(QStringLiteral("eventId")).toString().trimmed();
        if (!amountOk || !amountNumberOk ||
            amountValue.metaType().id() == QMetaType::Bool ||
            !std::isfinite(amountNumber) ||
            amountNumber != static_cast<double>(amount) ||
            amount == 0 ||
            std::abs(static_cast<double>(amount)) > 1000000000.0 ||
            source.isEmpty() || source.size() > 64 ||
            description.size() > 512 ||
            idempotencyKey.isEmpty() || idempotencyKey.size() > 200 ||
            eventId.size() > 200) {
            callback(false, {}, QStringLiteral(
                "Batch transaksi poin memuat transaksi yang tidak valid."));
            return;
        }

        body.insert(QStringLiteral("amount"), static_cast<double>(amount));
        body.insert(QStringLiteral("source"), source);
        body.insert(QStringLiteral("description"), description);
        body.insert(QStringLiteral("idempotencyKey"), idempotencyKey);
        body.insert(QStringLiteral("eventId"), eventId.isEmpty()
            ? QJsonValue(QJsonValue::Null)
            : QJsonValue(eventId));
        body.insert(
            QStringLiteral("metadata"),
            QJsonObject::fromVariantMap(
                transaction.value(QStringLiteral("metadata")).toMap()));
        transactionArray.append(body);
    }

    sendPointsBatch(
        QJsonObject{{QStringLiteral("transactions"), transactionArray}},
        std::move(callback),
        0);
}

void HostedCloudClient::sendPointsBatch(
    const QJsonObject &body,
    PointOperationCallback callback,
    int attempt)
{
    requestAuthenticated(
        QStringLiteral("POST"),
        QStringLiteral("/v1/points/apply-batch"),
        body,
        {},
        [this, body, callback = std::move(callback), attempt](
            const Response &response) mutable {
            const bool retryable = !response.success &&
                (response.status == 0 || response.status == 408 ||
                 response.status >= 500);
            if (retryable && attempt == 0) {
                QTimer::singleShot(
                    500,
                    this,
                    [this, body, callback = std::move(callback), attempt]() mutable {
                        sendPointsBatch(body, std::move(callback), attempt + 1);
                    });
                return;
            }
            finishPointsBatch(response, std::move(callback));
        });
}

void HostedCloudClient::finishPointsBatch(
    const Response &response,
    PointOperationCallback callback)
{
    if (!response.success) {
        callback(false, {
            {QStringLiteral("httpStatus"), response.status},
            {QStringLiteral("code"), response.code}
        }, errorMessage(response));
        return;
    }
    if (!response.data.isArray()) {
        callback(false, {}, QStringLiteral(
            "Respons batch transaksi poin JULE Cloud tidak valid."));
        return;
    }

    QVariantList results;
    for (const QJsonValue &entry : response.data.toArray()) {
        if (!entry.isObject()) {
            callback(false, {}, QStringLiteral(
                "Respons batch transaksi poin JULE Cloud tidak valid."));
            return;
        }
        const QJsonObject row = entry.toObject();
        if (!row.value(QStringLiteral("success")).isBool()) {
            callback(false, {}, QStringLiteral(
                "Respons batch transaksi poin JULE Cloud tidak valid."));
            return;
        }
        QVariantMap result = {
            {QStringLiteral("success"), row.value(QStringLiteral("success")).toBool()},
            {QStringLiteral("duplicate"), row.value(QStringLiteral("duplicate")).toBool()},
            {QStringLiteral("reason"), row.value(QStringLiteral("reason")).toString()},
            {QStringLiteral("transactionId"),
             row.value(QStringLiteral("transaction_id")).toString()},
            {QStringLiteral("profileId"), row.value(QStringLiteral("profile_id")).toString()}
        };
        const QJsonValue balance = row.value(QStringLiteral("balance"));
        if (!balance.isNull() && !balance.isUndefined()) {
            qint64 points = 0;
            if (!readSafeInteger(balance, points) || points < 0) {
                callback(false, {}, QStringLiteral(
                    "Respons batch poin JULE Cloud memuat saldo yang tidak valid."));
                return;
            }
            result.insert(QStringLiteral("points"), points);
        }
        results.push_back(result);
    }
    callback(true, {{QStringLiteral("results"), results}}, {});
}

void HostedCloudClient::sendPointsTransaction(
    const QJsonObject &body,
    PointOperationCallback callback,
    int attempt)
{
    requestAuthenticated(
        QStringLiteral("POST"),
        QStringLiteral("/v1/points/apply"),
        body,
        {},
        [this, body, callback = std::move(callback), attempt](
            const Response &response) mutable {
            const bool retryable = !response.success &&
                (response.status == 0 || response.status == 408 ||
                 response.status >= 500);
            if (retryable && attempt == 0) {
                QTimer::singleShot(
                    500,
                    this,
                    [this, body, callback = std::move(callback), attempt]() mutable {
                        sendPointsTransaction(
                            body, std::move(callback), attempt + 1);
                    });
                return;
            }
            finishPointsTransaction(response, std::move(callback));
        });
}

void HostedCloudClient::finishPointsTransaction(
    const Response &response,
    PointOperationCallback callback)
{
    if (!response.success) {
        callback(false, {
            {QStringLiteral("httpStatus"), response.status},
            {QStringLiteral("code"), response.code}
        }, errorMessage(response));
        return;
    }
    if (!response.data.isArray() || response.data.toArray().isEmpty() ||
        !response.data.toArray().first().isObject()) {
        callback(false, {}, QStringLiteral(
            "Respons transaksi poin JULE Cloud tidak valid."));
        return;
    }
    const QJsonObject row = response.data.toArray().first().toObject();
    if (!row.value(QStringLiteral("success")).isBool()) {
        callback(false, {}, QStringLiteral(
            "Respons transaksi poin JULE Cloud tidak valid."));
        return;
    }

    QVariantMap result = {
        {QStringLiteral("success"), row.value(QStringLiteral("success")).toBool()},
        {QStringLiteral("duplicate"), row.value(QStringLiteral("duplicate")).toBool()},
        {QStringLiteral("reason"), row.value(QStringLiteral("reason")).toString()},
        {QStringLiteral("transactionId"),
         row.value(QStringLiteral("transaction_id")).toString()},
        {QStringLiteral("profileId"), row.value(QStringLiteral("profile_id")).toString()}
    };
    const QJsonValue balance = row.value(QStringLiteral("balance"));
    if (balance.isNull() || balance.isUndefined()) {
        result.insert(QStringLiteral("points"), QVariant());
    } else {
        qint64 points = 0;
        if (!readSafeInteger(balance, points) || points < 0) {
            callback(false, {}, QStringLiteral(
                "Respons transaksi poin JULE Cloud memuat saldo yang tidak valid."));
            return;
        }
        result.insert(QStringLiteral("points"), points);
    }
    callback(true, result, {});
}

void HostedCloudClient::send(
    const QString &method,
    const QString &path,
    const QJsonObject &body,
    const QString &accessToken,
    const QUrlQuery &query,
    ResponseHandler handler)
{
    QUrl url = configuration_.projectUrl();
    url.setPath(QStringLiteral("/functions/v1/jule-api") + path);
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setRawHeader("apikey", configuration_.publishableKey().toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::ManualRedirectPolicy);
    if (!accessToken.isEmpty()) {
        request.setRawHeader(
            "Authorization",
            QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
    }

    QByteArray payload;
    if (method != QStringLiteral("GET")) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
    }

    QNetworkReply *reply = networkAccessManager_->sendCustomRequest(
        request, method.toLatin1(), payload);
    auto *timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply] {
        reply->setProperty("juleRequestTimedOut", true);
        reply->abort();
    });
    timeout->start(kRequestTimeoutMs);
    connect(reply, &QNetworkReply::finished, this, [reply, timeout, handler = std::move(handler)] {
        timeout->stop();
        Response response;
        response.status = reply->attribute(
            QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray responseBody = reply->readAll();
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(responseBody, &parseError);
        if (reply->property("juleRequestTimedOut").toBool()) {
            response.code = QStringLiteral("request_timeout");
        } else if (reply->error() != QNetworkReply::NoError && response.status == 0) {
            response.message = QStringLiteral("Koneksi ke JULE Cloud gagal.");
        } else if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            response.code = QStringLiteral("invalid_api_response");
        } else {
            const QJsonObject payloadObject = document.object();
            response.success = response.status >= 200 && response.status < 300 &&
                payloadObject.value(QStringLiteral("success")).toBool();
            response.code = payloadObject.value(QStringLiteral("code")).toString();
            response.data = payloadObject.value(QStringLiteral("data"));
            if (!response.success && response.code.isEmpty()) {
                response.code = QStringLiteral("request_failed");
            }
        }
        reply->deleteLater();
        handler(response);
    });
}

void HostedCloudClient::requestAuthenticated(
    const QString &method,
    const QString &path,
    const QJsonObject &body,
    const QUrlQuery &query,
    ResponseHandler handler)
{
    if (session_.isEmpty()) {
        Response response;
        response.status = 401;
        response.code = QStringLiteral("user_auth_required");
        handler(response);
        return;
    }

    const QDateTime expiry =
        parseTimestamp(session_.value(QStringLiteral("accessExpiresAt")).toString());
    if (expiry <= QDateTime::currentDateTimeUtc().addMSecs(kRefreshBeforeExpiryMs)) {
        refreshSession([this, method, path, body, query, handler = std::move(handler)](
                           bool refreshed) mutable {
            if (!refreshed) {
                Response response;
                response.status = 503;
                response.code = QStringLiteral("session_refresh_failed");
                handler(response);
                return;
            }
            send(
                method,
                path,
                body,
                session_.value(QStringLiteral("accessToken")).toString(),
                query,
                [this, handler = std::move(handler)](const Response &response) mutable {
                    if (response.status == 401) {
                        invalidateSession();
                    }
                    handler(response);
                });
        });
        return;
    }

    send(
        method,
        path,
        body,
        session_.value(QStringLiteral("accessToken")).toString(),
        query,
        [this, method, path, body, query, handler = std::move(handler)](
            const Response &response) mutable {
            if (response.status != 401) {
                handler(response);
                return;
            }
            refreshSession([
                this,
                method,
                path,
                body,
                query,
                handler = std::move(handler)
            ](bool refreshed) mutable {
                if (!refreshed) {
                    handler(Response{
                        false, 503, QStringLiteral("session_refresh_failed"),
                        QString(), {}
                    });
                    return;
                }
                send(
                    method,
                    path,
                    body,
                    session_.value(QStringLiteral("accessToken")).toString(),
                    query,
                    [this, handler = std::move(handler)](
                        const Response &retryResponse) mutable {
                        if (retryResponse.status == 401) {
                            invalidateSession();
                        }
                        handler(retryResponse);
                    });
            });
        });
}

void HostedCloudClient::refreshSession(RefreshHandler handler)
{
    if (refreshing_) {
        refreshHandlers_.push_back(std::move(handler));
        return;
    }
    if (session_.isEmpty()) {
        handler(false);
        return;
    }
    if (parseTimestamp(session_.value(QStringLiteral("refreshExpiresAt")).toString()) <=
        QDateTime::currentDateTimeUtc()) {
        invalidateSession();
        handler(false);
        return;
    }

    refreshing_ = true;
    refreshHandlers_.push_back(std::move(handler));
    send(
        QStringLiteral("POST"),
        QStringLiteral("/v1/auth/refresh"),
        {{QStringLiteral("refreshToken"),
          session_.value(QStringLiteral("refreshToken")).toString()}},
        {},
        {},
        [this](const Response &response) {
            finishRefresh(response.success, response);
        });
}

void HostedCloudClient::finishRefresh(bool success, const Response &response)
{
    if (success && response.data.isObject()) {
        const QJsonObject refreshed = validatedSession(response.data.toObject());
        if (!refreshed.isEmpty()) {
            try {
                storeSession(refreshed);
                session_ = refreshed;
                emit sessionChanged(user());
            } catch (const std::exception &) {
                success = false;
            }
        } else {
            success = false;
        }
    } else {
        success = false;
    }

    if (!success && response.status == 401) {
        invalidateSession();
    }
    refreshing_ = false;
    const QVector<RefreshHandler> handlers = std::move(refreshHandlers_);
    refreshHandlers_.clear();
    for (const RefreshHandler &handler : handlers) {
        handler(success);
    }
}

void HostedCloudClient::storeSession(const QJsonObject &session)
{
    const QByteArray serialized = QJsonDocument(session).toJson(QJsonDocument::Compact);
    credentialStore_.applyChanges({
        {CredentialId::JuleCloudSession, QString::fromUtf8(serialized)}
    });
}

void HostedCloudClient::clearSession()
{
    credentialStore_.applyChanges({
        {CredentialId::JuleCloudSession, std::nullopt}
    });
}

void HostedCloudClient::invalidateSession()
{
    try {
        clearSession();
    } catch (const std::exception &) {
        setStatus(QStringLiteral(
            "Sesi tidak valid, tetapi tidak dapat dihapus dari Windows Credential Manager."));
    }
    session_ = QJsonObject{};
    emit sessionChanged({});
}

void HostedCloudClient::setStatus(const QString &message)
{
    statusMessage_ = message;
    emit statusChanged(message);
}

void HostedCloudClient::setBusy(bool busy)
{
    if (busy_ == busy) {
        return;
    }
    busy_ = busy;
    emit busyChanged(busy);
}

QString HostedCloudClient::errorMessage(const Response &response) const
{
    if (!response.message.isEmpty()) {
        return response.message;
    }
    if (response.code == QStringLiteral("invalid_credentials")) {
        return QStringLiteral("Username atau kata sandi salah.");
    }
    if (response.code == QStringLiteral("auth_rate_limited") || response.status == 429) {
        return QStringLiteral("Terlalu banyak percobaan login. Coba lagi nanti.");
    }
    if (response.code == QStringLiteral("password_reset_required")) {
        return QStringLiteral("Kata sandi sementara harus diganti sebelum layanan cloud digunakan.");
    }
    if (response.code == QStringLiteral("session_refresh_failed")) {
        return QStringLiteral("Sesi JULE Cloud tidak dapat diperbarui. Periksa koneksi atau masuk kembali.");
    }
    if (response.code == QStringLiteral("request_timeout")) {
        return QStringLiteral("Permintaan ke JULE Cloud melewati batas waktu. Coba lagi.");
    }
    if (response.code == QStringLiteral("tenant_membership_required") ||
        response.status == 403) {
        return QStringLiteral("Akun JULE Cloud tidak memiliki akses tenant yang diperlukan.");
    }
    if (response.code == QStringLiteral("invalid_session") ||
        response.code == QStringLiteral("user_auth_required") ||
        response.status == 401) {
        return QStringLiteral("Sesi JULE Cloud tidak valid atau telah berakhir. Silakan masuk kembali.");
    }
    if (response.status == 408 || response.status >= 500 || response.status == 0) {
        return QStringLiteral("JULE Cloud sementara tidak tersedia. Periksa koneksi dan coba lagi.");
    }
    if (response.code == QStringLiteral("invalid_api_response")) {
        return QStringLiteral("Respons Hosted API JULE Cloud tidak valid.");
    }
    return QStringLiteral("Operasi JULE Cloud gagal (HTTP %1).").arg(response.status);
}

QJsonObject HostedCloudClient::validatedSession(const QJsonObject &input)
{
    const QString accessToken = input.value(QStringLiteral("accessToken")).toString();
    const QString refreshToken = input.value(QStringLiteral("refreshToken")).toString();
    const QString accessExpiresAt = input.value(QStringLiteral("accessExpiresAt")).toString();
    const QString refreshExpiresAt = input.value(QStringLiteral("refreshExpiresAt")).toString();
    const QJsonObject user = input.value(QStringLiteral("user")).toObject();
    const QString userId = user.value(QStringLiteral("id")).toString();
    const QString username = user.value(QStringLiteral("username")).toString();
    const QString role = user.value(QStringLiteral("role")).toString();
    const QStringList roles = {
        QStringLiteral("owner"),
        QStringLiteral("admin"),
        QStringLiteral("operator"),
        QStringLiteral("viewer"),
        QStringLiteral("user")
    };
    if (!validOpaqueToken(accessToken) ||
        !validOpaqueToken(refreshToken) ||
        !parseTimestamp(accessExpiresAt).isValid() ||
        !parseTimestamp(refreshExpiresAt).isValid() ||
        userId.isEmpty() || userId.size() > 128 ||
        username.isEmpty() || username.size() > 128 ||
        !roles.contains(role) ||
        !user.value(QStringLiteral("tenantReady")).toBool() ||
        !user.value(QStringLiteral("requiresPasswordReset")).isBool()) {
        return {};
    }
    const QJsonObject safeUser = {
        {QStringLiteral("id"), userId},
        {QStringLiteral("username"), username},
        {QStringLiteral("role"), role},
        {QStringLiteral("tenantReady"), user.value(QStringLiteral("tenantReady"))},
        {QStringLiteral("requiresPasswordReset"),
         user.value(QStringLiteral("requiresPasswordReset"))}
    };
    return {
        {QStringLiteral("accessToken"), accessToken},
        {QStringLiteral("refreshToken"), refreshToken},
        {QStringLiteral("accessExpiresAt"), accessExpiresAt},
        {QStringLiteral("refreshExpiresAt"), refreshExpiresAt},
        {QStringLiteral("user"), safeUser}
    };
}

QDateTime HostedCloudClient::parseTimestamp(const QString &value)
{
    QDateTime timestamp = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!timestamp.isValid()) {
        timestamp = QDateTime::fromString(value, Qt::ISODate);
    }
    return timestamp.toUTC();
}

bool HostedCloudClient::isValidLogin(const QString &username, const QString &password)
{
    static const QRegularExpression usernamePattern(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{2,31}$"));
    return usernamePattern.match(username.trimmed()).hasMatch() &&
        password.size() >= 6 &&
        password.size() <= 128 &&
        password.toUtf8().size() <= 512;
}

} // namespace jule
