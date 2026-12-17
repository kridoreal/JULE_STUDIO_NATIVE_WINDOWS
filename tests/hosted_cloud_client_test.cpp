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

QTEST_GUILESS_MAIN(HostedCloudClientTest)
#include "hosted_cloud_client_test.moc"
