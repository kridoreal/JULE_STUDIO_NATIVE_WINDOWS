#include "credential_store.h"

#include <QByteArray>
#include <QChar>

#include <stdexcept>
#include <string>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
#endif

namespace jule {
namespace {

[[noreturn]] void fail(const char *message)
{
    throw std::runtime_error(message);
}

#ifdef Q_OS_WIN
[[noreturn]] void failWindows(const char *operation, DWORD error)
{
    const QByteArray message = QByteArray(operation) + " failed with Windows error " +
        QByteArray::number(error) + ".";
    throw std::runtime_error(message.constData());
}

std::optional<QString> readWindowsCredential(const QString &target)
{
    PCREDENTIALW credential = nullptr;
    const std::wstring targetName = target.toStdWString();
    if (!CredReadW(targetName.c_str(), CRED_TYPE_GENERIC, 0, &credential)) {
        const DWORD error = GetLastError();
        if (error == ERROR_NOT_FOUND) {
            return std::nullopt;
        }
        failWindows("CredReadW", error);
    }

    const DWORD blobSize = credential->CredentialBlobSize;
    if (!credential->CredentialBlob || blobSize == 0 ||
        blobSize > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        CredFree(credential);
        fail("Windows Credential Manager returned invalid credential data.");
    }
    const QString value = QString::fromUtf8(
        reinterpret_cast<const char *>(credential->CredentialBlob),
        static_cast<qsizetype>(blobSize));
    CredFree(credential);
    return value;
}

void writeWindowsCredential(const QString &target, const QString &value)
{
    const QByteArray blob = value.toUtf8();
    if (blob.isEmpty() || blob.size() > CredentialStore::MaximumCredentialBytes) {
        fail("Credential size is outside the Windows Credential Manager limit.");
    }

    const std::wstring targetName = target.toStdWString();
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(targetName.c_str());
    credential.CredentialBlobSize = static_cast<DWORD>(blob.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(
        const_cast<char *>(blob.constData()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR>(L"JULE Studio");
    credential.Comment = const_cast<LPWSTR>(L"Managed by JULE Studio Native");
    if (!CredWriteW(&credential, 0)) {
        failWindows("CredWriteW", GetLastError());
    }
}

void deleteWindowsCredential(const QString &target)
{
    const std::wstring targetName = target.toStdWString();
    if (!CredDeleteW(targetName.c_str(), CRED_TYPE_GENERIC, 0)) {
        const DWORD error = GetLastError();
        if (error != ERROR_NOT_FOUND) {
            failWindows("CredDeleteW", error);
        }
    }
}
#endif

void validateCredentialValue(const QString &value)
{
    if (value.isEmpty()) {
        fail("Credential value must not be empty.");
    }
    for (const QChar character : value) {
        if (character.isNull() || character.category() == QChar::Other_Control) {
            fail("Credential value contains a control character.");
        }
    }
    const QByteArray encoded = value.toUtf8();
#ifdef Q_OS_WIN
    if (encoded.size() > CredentialStore::MaximumCredentialBytes) {
        fail("Credential size is outside the Windows Credential Manager limit.");
    }
#else
    Q_UNUSED(encoded);
#endif
}

} // namespace

CredentialStore::CredentialStore(QString targetPrefix)
    : targetPrefix_(std::move(targetPrefix))
{
    if (targetPrefix_.isEmpty() || targetPrefix_.size() > 128) {
        fail("Credential storage requires a valid application target prefix.");
    }
    for (const QChar character : targetPrefix_) {
        if (character.isNull() || character.category() == QChar::Other_Control) {
            fail("Credential storage target prefix contains a control character.");
        }
    }
}

bool CredentialStore::isAvailable() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

std::optional<QString> CredentialStore::read(CredentialId id) const
{
#ifdef Q_OS_WIN
    return readWindowsCredential(targetName(id));
#else
    Q_UNUSED(id);
    fail("OS-backed credential storage is only available on Windows.");
#endif
}

QVector<CredentialChange> CredentialStore::applyChanges(
    const QVector<CredentialChange> &changes) const
{
#ifdef Q_OS_WIN
    QVector<CredentialChange> previous;
    QVector<CredentialId> seen;
    previous.reserve(changes.size());
    seen.reserve(changes.size());

    for (const CredentialChange &change : changes) {
        if (seen.contains(change.id)) {
            fail("Credential update contains a duplicate credential.");
        }
        seen.push_back(change.id);
        if (change.value) {
            validateCredentialValue(*change.value);
        }
        previous.push_back({change.id, read(change.id)});
    }

    qsizetype applied = 0;
    try {
        for (const CredentialChange &change : changes) {
            const QString target = targetName(change.id);
            if (change.value) {
                writeWindowsCredential(target, *change.value);
            } else {
                deleteWindowsCredential(target);
            }
            ++applied;
        }
    } catch (const std::exception &) {
        try {
            while (applied > 0) {
                --applied;
                const CredentialChange &original = previous[applied];
                const QString target = targetName(original.id);
                if (original.value) {
                    writeWindowsCredential(target, *original.value);
                } else {
                    deleteWindowsCredential(target);
                }
            }
        } catch (const std::exception &) {
            fail("Credential update failed and rollback was incomplete.");
        }
        throw;
    }
    return previous;
#else
    Q_UNUSED(changes);
    fail("OS-backed credential storage is only available on Windows.");
#endif
}

QString CredentialStore::targetName(CredentialId id) const
{
    QString suffix;
    switch (id) {
    case CredentialId::GeminiApiKey:
        suffix = "Gemini API key";
        break;
    case CredentialId::DeepgramApiKey:
        suffix = "Deepgram API key";
        break;
    case CredentialId::TikTokApiKey:
        suffix = "TikTok API key";
        break;
    case CredentialId::JuleCloudSession:
        suffix = "JULE Cloud session";
        break;
    default:
        fail("Unknown credential identifier.");
    }
    return targetPrefix_ + QStringLiteral(" - ") + suffix;
}

} // namespace jule
