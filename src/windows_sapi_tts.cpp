#include "windows_sapi_tts.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QFile>
#include <QStandardPaths>
#include <QDir>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <memory>

namespace jule {

WindowsSapiTts::WindowsSapiTts(QObject *parent)
    : QObject(parent)
{
}

bool WindowsSapiTts::isSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString WindowsSapiTts::powerShellExecutable()
{
    return QStringLiteral("powershell.exe");
}

void WindowsSapiTts::getVoices(VoicesCallback callback)
{
    if (!isSupported()) {
        callback(false, {}, QStringLiteral("Windows SAPI hanya tersedia pada Windows."));
        return;
    }

    auto *process = new QProcess(this);
    const QString script =
        QStringLiteral(
            "$ErrorActionPreference='Stop'; "
            "Add-Type -AssemblyName System.Speech; "
            "$synth=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
            "$voices=@($synth.GetInstalledVoices() | Where-Object {$_.Enabled} | "
            "ForEach-Object { @{ name=$_.VoiceInfo.Name; language=$_.VoiceInfo.Culture.Name } }); "
            "ConvertTo-Json -InputObject $voices -Compress; "
            "$synth.Dispose()");
    connect(process, &QProcess::errorOccurred, this,
            [process, callback](QProcess::ProcessError) {
        callback(false, {}, QStringLiteral("Windows SAPI tidak dapat dijalankan."));
        process->deleteLater();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [process, callback](int exitCode, QProcess::ExitStatus) {
        if (exitCode != 0) {
            callback(false, {}, QString::fromUtf8(process->readAllStandardError()).trimmed());
            process->deleteLater();
            return;
        }
        QJsonParseError parseError;
        const QByteArray output = process->readAllStandardOutput();
        const QJsonDocument document =
            QJsonDocument::fromJson(output, &parseError);
        if (parseError.error != QJsonParseError::NoError ||
            (!document.isArray() && !document.isObject())) {
            callback(false, {}, QStringLiteral("Respons voice Windows SAPI tidak valid."));
            process->deleteLater();
            return;
        }
        QVariantList voices;
        if (document.isArray()) {
            voices = document.array().toVariantList();
        } else {
            voices.push_back(document.object().toVariantMap());
        }
        callback(true, voices, {});
        process->deleteLater();
    });
    process->start(powerShellExecutable(), {
        "-NoLogo", "-NoProfile", "-NonInteractive",
        "-ExecutionPolicy", "Bypass", "-Command", script
    });
}

void WindowsSapiTts::synthesize(
    const QString &text,
    const QString &voice,
    double rate,
    double volume,
    SynthesizeCallback callback)
{
    const QString cleanText = text.trimmed();
    if (!isSupported()) {
        callback(false, {}, QStringLiteral("Windows SAPI hanya tersedia pada Windows."));
        return;
    }
    if (cleanText.isEmpty() || cleanText.size() > 2000) {
        callback(false, {}, QStringLiteral("Teks TTS harus 1–2000 karakter."));
        return;
    }

    const QString tempDirectory =
        QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString outputPath =
        QDir(tempDirectory).filePath(
            QStringLiteral("jule-sapi-%1.wav")
                .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    const double safeRate = std::clamp(rate, 0.5, 2.0);
    const double safeVolume = std::clamp(volume, 0.0, 1.0);
    const QString script =
        QStringLiteral(
            "$ErrorActionPreference='Stop'; "
            "$payload=[Console]::In.ReadToEnd()|ConvertFrom-Json; "
            "Add-Type -AssemblyName System.Speech; "
            "$synth=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
            "if($payload.voice){$synth.SelectVoice($payload.voice)}; "
            "$synth.Rate=[Math]::Max(-10,[Math]::Min(10,[Math]::Round(($payload.rate-1)*10))); "
            "$synth.Volume=[Math]::Max(0,[Math]::Min(100,[Math]::Round($payload.volume*100))); "
            "$synth.SetOutputToWaveFile($env:JULE_SAPI_OUTPUT); "
            "$synth.Speak($payload.text); $synth.Dispose()");

    auto *process = new QProcess(this);
    auto settled = std::make_shared<bool>(false);
    auto timedOut = std::make_shared<bool>(false);
    auto *timeoutTimer = new QTimer(process);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, process, [process, timedOut] {
        *timedOut = true;
        process->kill();
    });
    timeoutTimer->start(30000);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("JULE_SAPI_OUTPUT"), outputPath);
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::errorOccurred, this,
            [process, callback, outputPath, settled, timeoutTimer](
                QProcess::ProcessError) {
        if (*settled) return;
        *settled = true;
        timeoutTimer->stop();
        QFile::remove(outputPath);
        callback(false, {}, QStringLiteral("Windows SAPI tidak dapat dijalankan."));
        process->deleteLater();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [process, callback, outputPath, settled, timedOut, timeoutTimer](
                int exitCode, QProcess::ExitStatus) {
        if (*settled) return;
        *settled = true;
        timeoutTimer->stop();
        if (*timedOut) {
            QFile::remove(outputPath);
            callback(false, {}, QStringLiteral("Windows SAPI melewati batas waktu."));
            process->deleteLater();
            return;
        }
        if (exitCode != 0) {
            const QString error =
                QString::fromUtf8(process->readAllStandardError()).trimmed();
            QFile::remove(outputPath);
            callback(false, {}, error.isEmpty()
                ? QStringLiteral("Windows SAPI gagal menghasilkan audio.")
                : error);
            process->deleteLater();
            return;
        }
        QFile file(outputPath);
        if (!file.open(QIODevice::ReadOnly)) {
            QFile::remove(outputPath);
            callback(false, {}, QStringLiteral("File audio Windows SAPI tidak dapat dibaca."));
            process->deleteLater();
            return;
        }
        const QByteArray wav = file.readAll();
        file.close();
        QFile::remove(outputPath);
        callback(!wav.isEmpty(), wav,
                 wav.isEmpty() ? QStringLiteral("Windows SAPI menghasilkan audio kosong.") : QString());
        process->deleteLater();
    });
    process->start(powerShellExecutable(), {
        "-NoLogo", "-NoProfile", "-NonInteractive",
        "-ExecutionPolicy", "Bypass", "-Command", script
    });
    if (process->state() == QProcess::NotRunning) {
        if (!*settled) {
            *settled = true;
            timeoutTimer->stop();
            callback(false, {}, QStringLiteral("Windows SAPI tidak dapat dijalankan."));
        }
        process->deleteLater();
        return;
    }
    QJsonObject payload{
        {"text", cleanText},
        {"voice", voice},
        {"rate", safeRate},
        {"volume", safeVolume}
    };
    process->write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    process->closeWriteChannel();
}

} // namespace jule
