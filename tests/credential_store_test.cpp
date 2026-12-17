#include "credential_store.h"

#include <QUuid>
#include <QtTest>

#include <stdexcept>

class CredentialStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void roundTripsAndRemovesCredentials();
    void rejectsDuplicateAndEmptyChanges();
    void cleanup();

private:
    QString credentialPrefix_;
};

void CredentialStoreTest::roundTripsAndRemovesCredentials()
{
    credentialPrefix_ = QStringLiteral("JULE Studio Native Test ") +
        QUuid::createUuid().toString(QUuid::WithoutBraces);
    jule::CredentialStore store(credentialPrefix_);
    if (!store.isAvailable()) {
        QSKIP("Windows Credential Manager is only available on Windows.");
    }

    const auto previous = store.applyChanges({
        {jule::CredentialId::GeminiApiKey, QStringLiteral("test-gemini-secret")},
        {jule::CredentialId::DeepgramApiKey, QStringLiteral("test-deepgram-secret")},
        {jule::CredentialId::JuleCloudSession, QStringLiteral("{\"accessToken\":\"test-session\"}")}
    });
    QVERIFY(previous.size() == 3);
    QVERIFY(store.read(jule::CredentialId::GeminiApiKey).has_value());
    QCOMPARE(
        *store.read(jule::CredentialId::GeminiApiKey),
        QStringLiteral("test-gemini-secret"));
    QCOMPARE(
        *store.read(jule::CredentialId::DeepgramApiKey),
        QStringLiteral("test-deepgram-secret"));
    QCOMPARE(
        *store.read(jule::CredentialId::JuleCloudSession),
        QStringLiteral("{\"accessToken\":\"test-session\"}"));

    store.applyChanges({
        {jule::CredentialId::GeminiApiKey, std::nullopt},
        {jule::CredentialId::DeepgramApiKey, std::nullopt},
        {jule::CredentialId::JuleCloudSession, std::nullopt}
    });
    QVERIFY(!store.read(jule::CredentialId::GeminiApiKey).has_value());
    QVERIFY(!store.read(jule::CredentialId::DeepgramApiKey).has_value());
    QVERIFY(!store.read(jule::CredentialId::JuleCloudSession).has_value());
}

void CredentialStoreTest::cleanup()
{
    if (credentialPrefix_.isEmpty()) {
        return;
    }

    try {
        jule::CredentialStore store(credentialPrefix_);
        if (!store.isAvailable()) {
            credentialPrefix_.clear();
            return;
        }
        store.applyChanges({
            {jule::CredentialId::GeminiApiKey, std::nullopt},
            {jule::CredentialId::DeepgramApiKey, std::nullopt},
            {jule::CredentialId::TikTokApiKey, std::nullopt},
            {jule::CredentialId::JuleCloudSession, std::nullopt}
        });
    } catch (const std::exception &error) {
        credentialPrefix_.clear();
        QFAIL(qPrintable(QString::fromUtf8(error.what())));
    }
    credentialPrefix_.clear();
}

void CredentialStoreTest::rejectsDuplicateAndEmptyChanges()
{
    jule::CredentialStore store;
    if (!store.isAvailable()) {
        QSKIP("Windows Credential Manager is only available on Windows.");
    }

    QVERIFY_EXCEPTION_THROWN(
        store.applyChanges({
            {jule::CredentialId::GeminiApiKey, QStringLiteral("first")},
            {jule::CredentialId::GeminiApiKey, QStringLiteral("second")}
        }),
        std::runtime_error);
    QVERIFY_EXCEPTION_THROWN(
        store.applyChanges({
            {jule::CredentialId::GeminiApiKey, QString()}
        }),
        std::runtime_error);
}

QTEST_GUILESS_MAIN(CredentialStoreTest)

#include "credential_store_test.moc"
