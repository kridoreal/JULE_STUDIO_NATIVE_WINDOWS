#pragma once

#include <QString>
#include <QVector>

#include <optional>

namespace jule {

enum class CredentialId
{
    GeminiApiKey,
    DeepgramApiKey,
    TikTokApiKey,
    JuleCloudSession
};

struct CredentialChange
{
    CredentialId id;
    std::optional<QString> value;
};

class CredentialStore final
{
public:
    static constexpr qsizetype MaximumCredentialBytes = 2560;

    explicit CredentialStore(QString targetPrefix = "JULE Studio Native");

    bool isAvailable() const;
    std::optional<QString> read(CredentialId id) const;
    QVector<CredentialChange> applyChanges(
        const QVector<CredentialChange> &changes) const;

private:
    QString targetName(CredentialId id) const;

    QString targetPrefix_;
};

} // namespace jule
