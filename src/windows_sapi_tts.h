#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include <functional>

class QProcess;

namespace jule {

class WindowsSapiTts final : public QObject
{
    Q_OBJECT

public:
    using VoicesCallback =
        std::function<void(bool success, const QVariantList &voices, const QString &error)>;
    using SynthesizeCallback =
        std::function<void(bool success, const QByteArray &wav, const QString &error)>;

    explicit WindowsSapiTts(QObject *parent = nullptr);

    static bool isSupported();
    void getVoices(VoicesCallback callback);
    void synthesize(
        const QString &text,
        const QString &voice,
        double rate,
        double volume,
        SynthesizeCallback callback);

private:
    static QString powerShellExecutable();
};

} // namespace jule
