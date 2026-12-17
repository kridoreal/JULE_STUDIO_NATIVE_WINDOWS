#include "hosted_api_configuration.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>
#include <utility>

namespace jule {
namespace {

constexpr auto kProjectHost = "lflryivejdxiidyovsnk.supabase.co";

bool hasValue(const QProcessEnvironment &environment, const QString &name)
{
    return !environment.value(name).trimmed().isEmpty();
}

bool isPrivilegedKey(const QString &key)
{
    if (key.startsWith(QStringLiteral("sb_secret_"))) {
        return true;
    }

    const QStringList parts = key.split(QLatin1Char('.'));
    if (parts.size() != 3) {
        return false;
    }

    const QByteArray payload = QByteArray::fromBase64(
        parts[1].toLatin1(),
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const QJsonDocument document = QJsonDocument::fromJson(payload);
    return document.isObject() &&
        document.object().value(QStringLiteral("role")).toString() ==
            QStringLiteral("service_role");
}

bool isValidProjectUrl(const QString &value, QUrl *url)
{
    const QUrl parsed(value.trimmed(), QUrl::StrictMode);
    if (!parsed.isValid() ||
        parsed.scheme() != QStringLiteral("https") ||
        parsed.host().compare(QString::fromLatin1(kProjectHost), Qt::CaseInsensitive) != 0 ||
        !parsed.userInfo().isEmpty() ||
        (parsed.path() != QString() && parsed.path() != QStringLiteral("/")) ||
        !parsed.query().isEmpty() ||
        !parsed.fragment().isEmpty() ||
        parsed.port(-1) != -1) {
        return false;
    }
    *url = parsed;
    return true;
}

bool isValidJwksUrl(const QString &value)
{
    if (value.trimmed().isEmpty()) {
        return true;
    }

    QUrl url(value.trimmed(), QUrl::StrictMode);
    return url.isValid() &&
        url.scheme() == QStringLiteral("https") &&
        url.host().compare(QString::fromLatin1(kProjectHost), Qt::CaseInsensitive) == 0 &&
        url.userInfo().isEmpty() &&
        url.query().isEmpty() &&
        url.fragment().isEmpty();
}

bool containsProductionConfiguration(const QProcessEnvironment &environment)
{
    const QStringList productionKeys = {
        QStringLiteral("SUPABASE_URL_PRODUCTION"),
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_PRODUCTION"),
        QStringLiteral("SUPABASE_ANON_KEY_PRODUCTION"),
        QStringLiteral("KAK_JULE_API_KEY_PRODUCTION"),
        QStringLiteral("SUPABASE_SERVICE_ROLE_KEY_PRODUCTION"),
        QStringLiteral("SUPABASE_DB_URL_PRODUCTION"),
        QStringLiteral("DATABASE_URL_PRODUCTION"),
        QStringLiteral("SUPABASE_PRODUCTION_PROJECT_REF"),
        QStringLiteral("SUPABASE_MANAGEMENT_READ_TOKEN_PRODUCTION"),
        QStringLiteral("SUPABASE_ACCESS_TOKEN_PRODUCTION")
    };
    for (const QString &key : productionKeys) {
        if (hasValue(environment, key)) {
            return true;
        }
    }

    for (const QString &key : environment.keys()) {
        if ((key.contains(QStringLiteral("SUPABASE"), Qt::CaseInsensitive) ||
             key.contains(QStringLiteral("KAK_JULE"), Qt::CaseInsensitive) ||
             key.contains(QStringLiteral("DATABASE_URL"), Qt::CaseInsensitive)) &&
            key.contains(QStringLiteral("PRODUCTION"), Qt::CaseInsensitive) &&
            hasValue(environment, key)) {
            return true;
        }
    }
    return false;
}

} // namespace

HostedApiConfiguration::HostedApiConfiguration(
    State state,
    QString message,
    QUrl projectUrl,
    QString publishableKey)
    : state_(state),
      message_(std::move(message)),
      projectUrl_(std::move(projectUrl)),
      publishableKey_(std::move(publishableKey))
{
}

HostedApiConfiguration HostedApiConfiguration::fromEnvironment(
    const QProcessEnvironment &environment)
{
    const bool hasStagingValues =
        hasValue(environment, QStringLiteral("SUPABASE_URL_STAGING")) ||
        hasValue(environment, QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING")) ||
        hasValue(environment, QStringLiteral("SUPABASE_JWKS_URL_STAGING")) ||
        hasValue(environment, QStringLiteral("JULE_SUPABASE_ENVIRONMENT"));
    if (containsProductionConfiguration(environment)) {
        return {
            State::Invalid,
            QStringLiteral("Konfigurasi Supabase Production tidak diizinkan di aplikasi desktop.")
        };
    }
    if (hasValue(environment, QStringLiteral("SUPABASE_PROJECT_REF")) ||
        (hasValue(environment, QStringLiteral("SUPABASE_STAGING_PROJECT_REF")) &&
         environment.value(QStringLiteral("SUPABASE_STAGING_PROJECT_REF")).trimmed() !=
             QStringLiteral("lflryivejdxiidyovsnk"))) {
        return {
            State::Invalid,
            QStringLiteral("Referensi project Supabase tidak cocok dengan project Staging yang disetujui.")
        };
    }

    const QStringList forbiddenKeys = {
        QStringLiteral("SUPABASE_SERVICE_ROLE_KEY"),
        QStringLiteral("SUPABASE_SECRET_KEY"),
        QStringLiteral("SUPABASE_SECRET_KEYS"),
        QStringLiteral("SUPABASE_SERVICE_ROLE_KEY_STAGING"),
        QStringLiteral("SUPABASE_SECRET_KEY_STAGING"),
        QStringLiteral("SUPABASE_SECRET_KEYS_STAGING"),
        QStringLiteral("SUPABASE_MANAGEMENT_READ_TOKEN_STAGING"),
        QStringLiteral("SUPABASE_ACCESS_TOKEN_STAGING"),
        QStringLiteral("KAK_JULE_API_KEY"),
        QStringLiteral("KAK_JULE_API_KEY_STAGING"),
        QStringLiteral("JULE_RATE_LIMIT_SECRET"),
        QStringLiteral("JULE_RATE_LIMIT_SECRET_STAGING"),
        QStringLiteral("SUPABASE_DB_URL"),
        QStringLiteral("SUPABASE_DB_URL_STAGING"),
        QStringLiteral("DATABASE_URL"),
        QStringLiteral("DATABASE_URL_STAGING")
    };
    for (const QString &key : forbiddenKeys) {
        if (hasValue(environment, key)) {
            return {
                State::Invalid,
                QStringLiteral("Key privileged dan URL database langsung tidak diizinkan.")
            };
        }
    }

    if (!hasStagingValues) {
        return {
            State::NotConfigured,
            QStringLiteral("Hosted JULE Cloud Staging belum dikonfigurasi.")
        };
    }

    if (environment.value(QStringLiteral("JULE_SUPABASE_ENVIRONMENT")).trimmed() !=
        QStringLiteral("staging")) {
        return {
            State::Invalid,
            QStringLiteral("JULE_SUPABASE_ENVIRONMENT harus secara eksplisit bernilai staging.")
        };
    }

    const QString urlValue =
        environment.value(QStringLiteral("SUPABASE_URL_STAGING")).trimmed();
    const QString keyValue =
        environment.value(QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING")).trimmed();
    const QString jwksValue =
        environment.value(QStringLiteral("SUPABASE_JWKS_URL_STAGING")).trimmed();
    QUrl projectUrl;
    if (!isValidProjectUrl(urlValue, &projectUrl)) {
        return {
            State::Invalid,
            QStringLiteral("SUPABASE_URL_STAGING harus cocok dengan project Staging yang disetujui.")
        };
    }
    if (keyValue.isEmpty() || isPrivilegedKey(keyValue)) {
        return {
            State::Invalid,
            QStringLiteral("Publishable key Staging non-privileged wajib diisi.")
        };
    }
    if (!isValidJwksUrl(jwksValue)) {
        return {
            State::Invalid,
            QStringLiteral("SUPABASE_JWKS_URL_STAGING harus menggunakan host Staging yang disetujui.")
        };
    }

    const QStringList aliases = {
        QStringLiteral("SUPABASE_URL"),
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY"),
        QStringLiteral("SUPABASE_ANON_KEY"),
        QStringLiteral("SUPABASE_JWKS_URL")
    };
    const QStringList expectedValues = {
        urlValue,
        keyValue,
        keyValue,
        jwksValue
    };
    for (qsizetype i = 0; i < aliases.size(); ++i) {
        const QString aliasValue = environment.value(aliases[i]).trimmed();
        if (!aliasValue.isEmpty() && aliasValue != expectedValues[i]) {
            return {
                State::Invalid,
                QStringLiteral("Pengaturan Supabase tanpa scope bertentangan dengan Staging.")
            };
        }
    }

    return {
        State::Ready,
        QStringLiteral("Hosted JULE Cloud Staging telah dikonfigurasi."),
        projectUrl,
        keyValue
    };
}

HostedApiConfiguration HostedApiConfiguration::fromApplicationEnvironment(
    const QProcessEnvironment &environment)
{
    QProcessEnvironment effectiveEnvironment = environment;
    const QStringList stagingKeys = {
        QStringLiteral("JULE_SUPABASE_ENVIRONMENT"),
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("SUPABASE_JWKS_URL_STAGING")
    };
    const bool hasExplicitStagingConfig = std::any_of(
        stagingKeys.cbegin(),
        stagingKeys.cend(),
        [&effectiveEnvironment](const QString &key) {
            return hasValue(effectiveEnvironment, key);
        });
    if (!hasExplicitStagingConfig) {
        effectiveEnvironment.insert(
            QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
        effectiveEnvironment.insert(
            QStringLiteral("SUPABASE_URL_STAGING"),
            QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
        effectiveEnvironment.insert(
            QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
            QStringLiteral("sb_publishable_LcdkIjUMeIkA5OWkXCX_9A_haYV9Qqc"));
        effectiveEnvironment.insert(
            QStringLiteral("SUPABASE_JWKS_URL_STAGING"),
            QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co/auth/v1/.well-known/jwks.json"));
    }
    return fromEnvironment(effectiveEnvironment);
}

HostedApiConfiguration::State HostedApiConfiguration::state() const
{
    return state_;
}

QString HostedApiConfiguration::message() const
{
    return message_;
}

QUrl HostedApiConfiguration::projectUrl() const
{
    return projectUrl_;
}

QString HostedApiConfiguration::publishableKey() const
{
    return publishableKey_;
}

} // namespace jule
