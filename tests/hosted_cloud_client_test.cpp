#include "hosted_cloud_client.h"

#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QtTest>

using jule::CredentialStore;
using jule::HostedApiConfiguration;
using jule::HostedCloudClient;

namespace {

HostedApiConfiguration stagingConfiguration()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    return HostedApiConfiguration::fromEnvironment(environment);
}

} // namespace

class HostedCloudClientTest final : public QObject
{
    Q_OBJECT

private slots:
    void refusesLoginWithoutStagingConfiguration();
    void rejectsMalformedLoginBeforeNetworkOrCredentialAccess();
    void validatesPointOperationsBeforeRequiringSession();
    void rejectsInvalidPointBatchesBeforeRequiringSession();
};

void HostedCloudClientTest::refusesLoginWithoutStagingConfiguration()
{
    const HostedApiConfiguration configuration =
        HostedApiConfiguration::fromEnvironment(QProcessEnvironment{});
    CredentialStore credentials;
    HostedCloudClient client(configuration, credentials);
    QSignalSpy statusSpy(&client, &HostedCloudClient::statusChanged);

    client.login(QStringLiteral("studio_user"), QStringLiteral("password123"));

    QCOMPARE(statusSpy.count(), 1);
    QVERIFY(statusSpy.takeFirst().at(0).toString().contains(QStringLiteral("Staging")));
    QVERIFY(!client.isAuthenticated());
    QVERIFY(!client.isBusy());
}

void HostedCloudClientTest::rejectsMalformedLoginBeforeNetworkOrCredentialAccess()
{
    const HostedApiConfiguration configuration = stagingConfiguration();
    QVERIFY(configuration.state() == HostedApiConfiguration::State::Ready);
    CredentialStore credentials;
    HostedCloudClient client(configuration, credentials);
    QSignalSpy statusSpy(&client, &HostedCloudClient::statusChanged);
    QSignalSpy busySpy(&client, &HostedCloudClient::busyChanged);

    client.login(QStringLiteral("ab"), QStringLiteral("password123"));

    QCOMPARE(statusSpy.count(), 1);
    QVERIFY(statusSpy.takeFirst().at(0).toString().contains(QStringLiteral("format login")));
    QCOMPARE(busySpy.count(), 0);
    QVERIFY(!client.isAuthenticated());
}

void HostedCloudClientTest::validatesPointOperationsBeforeRequiringSession()
{
    const HostedApiConfiguration configuration = stagingConfiguration();
    CredentialStore credentials;
    HostedCloudClient client(configuration, credentials);
    QList<QString> errors;
    const HostedCloudClient::PointOperationCallback collectResult =
        [&errors](bool requestSucceeded, QVariantMap, QString errorMessage) {
            QVERIFY(!requestSucceeded);
            errors.push_back(errorMessage);
        };

    client.getPoints({
        {QStringLiteral("platform"), QStringLiteral("twitch")},
        {QStringLiteral("platformUserId"), QStringLiteral("viewer-1")},
        {QStringLiteral("username"), QStringLiteral("viewer")}
    }, collectResult);
    QCOMPARE(errors.size(), 1);
    QVERIFY(errors.last().toLower().contains(QStringLiteral("identitas akun")));

    client.applyPoints({
        {QStringLiteral("platform"), QStringLiteral("youtube")},
        {QStringLiteral("platformUserId"), QStringLiteral("viewer-1")},
        {QStringLiteral("username"), QStringLiteral("viewer")},
        {QStringLiteral("amount"), -10},
        {QStringLiteral("source"), QStringLiteral("throwables")}
    }, collectResult);
    QCOMPARE(errors.size(), 2);
    QVERIFY(errors.last().contains(QStringLiteral("Transaksi poin tidak valid")));

    client.getPoints({
        {QStringLiteral("platform"), QStringLiteral("youtube")},
        {QStringLiteral("platformUserId"), QStringLiteral("viewer-1")},
        {QStringLiteral("username"), QStringLiteral("viewer")}
    }, collectResult);
    QCOMPARE(errors.size(), 3);
    QVERIFY(errors.last().contains(QStringLiteral("Sesi JULE Cloud")));

    client.applyPoints({
        {QStringLiteral("platform"), QStringLiteral("youtube")},
        {QStringLiteral("platformUserId"), QStringLiteral("viewer-1")},
        {QStringLiteral("username"), QStringLiteral("viewer")},
        {QStringLiteral("amount"), -10},
        {QStringLiteral("source"), QStringLiteral("throwables")},
        {QStringLiteral("idempotencyKey"), QStringLiteral("native:test-1")},
        {QStringLiteral("eventId"), QStringLiteral("test-1")}
    }, collectResult);
    QCOMPARE(errors.size(), 4);
    QVERIFY(errors.last().contains(QStringLiteral("Sesi JULE Cloud")));
    QVERIFY(!client.isBusy());
}

void HostedCloudClientTest::rejectsInvalidPointBatchesBeforeRequiringSession()
{
    const HostedApiConfiguration configuration = stagingConfiguration();
    CredentialStore credentials;
    HostedCloudClient client(configuration, credentials);
    QString error;

    client.applyPointsBatch({}, [&error](
        bool requestSucceeded, QVariantMap, QString errorMessage) {
        QVERIFY(!requestSucceeded);
        error = errorMessage;
    });
    QVERIFY(error.contains(QStringLiteral("1")) &&
            error.contains(QStringLiteral("50")));

    client.applyPointsBatch({
        QVariantMap{
            {QStringLiteral("platform"), QStringLiteral("youtube")},
            {QStringLiteral("platformUserId"), QStringLiteral("viewer-1")},
            {QStringLiteral("username"), QStringLiteral("viewer")},
            {QStringLiteral("amount"), 5},
            {QStringLiteral("source"), QStringLiteral("test")},
            {QStringLiteral("idempotencyKey"), QStringLiteral("native:test-invalid")}
        },
        QVariantMap{
            {QStringLiteral("platform"), QStringLiteral("twitch")},
            {QStringLiteral("platformUserId"), QStringLiteral("viewer-2")},
            {QStringLiteral("username"), QStringLiteral("viewer-2")},
            {QStringLiteral("amount"), 5},
            {QStringLiteral("source"), QStringLiteral("test")},
            {QStringLiteral("idempotencyKey"), QStringLiteral("native:test-invalid-2")}
        }
    }, [&error](bool requestSucceeded, QVariantMap, QString errorMessage) {
        QVERIFY(!requestSucceeded);
        error = errorMessage;
    });
    QVERIFY(error.toLower().contains(QStringLiteral("identitas akun")));
}

QTEST_GUILESS_MAIN(HostedCloudClientTest)
#include "hosted_cloud_client_test.moc"
