#include "hosted_api_configuration.h"

#include <QtTest>

using jule::HostedApiConfiguration;

class HostedApiConfigurationTest final : public QObject
{
    Q_OBJECT

private slots:
    void noEnvironmentDisablesCloud();
    void applicationDefaultsToSuppliedStagingProject();
    void applicationDefaultsNeverOverrideProductionEnvironment();
    void validStagingConfigurationIsAccepted();
    void productionAndPrivilegedConfigurationAreRejected();
    void conflictingProjectReferenceIsRejected();
    void stagingAliasesMustNotConflict();
};

void HostedApiConfigurationTest::noEnvironmentDisablesCloud()
{
    const auto config =
        HostedApiConfiguration::fromEnvironment(QProcessEnvironment{});

    QVERIFY(config.state() == HostedApiConfiguration::State::NotConfigured);
    QVERIFY(config.projectUrl().isEmpty());
    QVERIFY(config.publishableKey().isEmpty());
}

void HostedApiConfigurationTest::applicationDefaultsToSuppliedStagingProject()
{
    const auto config =
        HostedApiConfiguration::fromApplicationEnvironment(QProcessEnvironment{});

    QVERIFY(config.state() == HostedApiConfiguration::State::Ready);
    QCOMPARE(config.projectUrl().host(),
             QStringLiteral("lflryivejdxiidyovsnk.supabase.co"));
    QCOMPARE(config.publishableKey(), QStringLiteral(
        "sb_publishable_LcdkIjUMeIkA5OWkXCX_9A_haYV9Qqc"));
}

void HostedApiConfigurationTest::applicationDefaultsNeverOverrideProductionEnvironment()
{
    QProcessEnvironment environment;
    environment.insert(
        QStringLiteral("SUPABASE_URL_PRODUCTION"),
        QStringLiteral("https://production.invalid"));

    const auto config = HostedApiConfiguration::fromApplicationEnvironment(environment);

    QVERIFY(config.state() == HostedApiConfiguration::State::Invalid);
    QVERIFY(config.publishableKey().isEmpty());
}

void HostedApiConfigurationTest::validStagingConfigurationIsAccepted()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));

    const auto config = HostedApiConfiguration::fromEnvironment(environment);

    QVERIFY(config.state() == HostedApiConfiguration::State::Ready);
    QCOMPARE(config.projectUrl().host(), QStringLiteral("lflryivejdxiidyovsnk.supabase.co"));
    QCOMPARE(config.publishableKey(), QStringLiteral("sb_publishable_test_value"));
}

void HostedApiConfigurationTest::productionAndPrivilegedConfigurationAreRejected()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("SUPABASE_URL_PRODUCTION"), QStringLiteral("https://prod.invalid"));
    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Invalid);

    environment = QProcessEnvironment{};
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_secret_not-for-desktop"));
    const auto config = HostedApiConfiguration::fromEnvironment(environment);
    QVERIFY(config.state() == HostedApiConfiguration::State::Invalid);
    QVERIFY(!config.message().contains(QStringLiteral("sb_secret_not-for-desktop")));

    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("a.eyJyb2xlIjoic2VydmljZV9yb2xlIn0.c"));
    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Invalid);

    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    environment.insert(
        QStringLiteral("DATABASE_URL"),
        QStringLiteral("postgresql://db.invalid"));
    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Invalid);
}

void HostedApiConfigurationTest::conflictingProjectReferenceIsRejected()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    environment.insert(
        QStringLiteral("SUPABASE_STAGING_PROJECT_REF"),
        QStringLiteral("unexpected-project"));

    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Invalid);
}

void HostedApiConfigurationTest::stagingAliasesMustNotConflict()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    environment.insert(
        QStringLiteral("SUPABASE_URL"),
        QStringLiteral("https://other-project.supabase.co"));

    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Invalid);

    environment.insert(
        QStringLiteral("SUPABASE_URL"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    QVERIFY(HostedApiConfiguration::fromEnvironment(environment).state() ==
            HostedApiConfiguration::State::Ready);
}

QTEST_GUILESS_MAIN(HostedApiConfigurationTest)
#include "hosted_api_configuration_test.moc"
