#include "speech_transcription_manager.h"

#include <QAudioFormat>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMediaDevices>

namespace jule {

SpeechTranscriptionManager::SpeechTranscriptionManager(QObject *parent)
    : QObject(parent)
{
    captureTimer_.setInterval(40);
    connect(&captureTimer_, &QTimer::timeout,
            this, &SpeechTranscriptionManager::captureAudio);
}

SpeechTranscriptionManager::~SpeechTranscriptionManager()
{
    stop();
}

bool SpeechTranscriptionManager::start(
    const QString &apiKey,
    const QString &language)
{
    if (isRunning()) return false;
    if (process_ || audioSource_) stop();
    if (apiKey.trimmed().isEmpty()) {
        status_ = "error";
        lastError_ = "Deepgram API key belum dikonfigurasi.";
        emit statusChanged(status_, lastError_);
        return false;
    }
    const QAudioDevice input = QMediaDevices::defaultAudioInput();
    if (input.isNull()) {
        status_ = "error";
        lastError_ = "Perangkat mikrofon tidak ditemukan.";
        emit statusChanged(status_, lastError_);
        return false;
    }

    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!input.isFormatSupported(format)) {
        format = input.preferredFormat();
        if (!canConvertSpeechAudioFormat(format)) {
            status_ = "error";
            lastError_ =
                "Format mikrofon tidak didukung; gunakan PCM 8-48 kHz dengan 1-8 channel.";
            emit statusChanged(status_, lastError_);
            return false;
        }
    }
    audioFormat_ = format;
    audioSource_ = new QAudioSource(input, format, this);

    stopping_ = false;
    process_ = new QProcess(this);
    connect(process_, &QProcess::readyReadStandardOutput,
            this, &SpeechTranscriptionManager::processOutput);
    connect(process_, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
        setError("Deepgram relay tidak dapat dijalankan.");
    });
    connect(process_, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (!stopping_ && status_ == "recording") {
            const QString message = exitStatus == QProcess::CrashExit
                ? QStringLiteral("Deepgram relay berhenti secara tidak terduga.")
                : QStringLiteral("Deepgram relay berhenti (kode %1).").arg(exitCode);
            setError(message);
        }
        if (process_) {
            process_->deleteLater();
            process_ = nullptr;
        }
    });
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("DEEPGRAM_API_KEY", apiKey);
    environment.insert("DEEPGRAM_LANGUAGE",
                       language == "en-US" ? "en-US" : "id");
    environment.insert("DEEPGRAM_SAMPLE_RATE",
                       QString::number(audioFormat_.sampleRate()));
    environment.insert("DEEPGRAM_CHANNELS",
                       QString::number(audioFormat_.channelCount()));
    process_->setProcessEnvironment(environment);
    const QString script = QDir(QCoreApplication::applicationDirPath())
        .filePath("speech-sidecar/deepgram_relay.js");
    const QString bundledNode = QDir(QCoreApplication::applicationDirPath())
        .filePath("node.exe");
    process_->start(
        QFileInfo(bundledNode).isFile() ? bundledNode : QStringLiteral("node"),
        {script});
    if (!process_->waitForStarted(5000)) {
        stop();
        setError("Deepgram relay Node.js gagal dimulai.");
        return false;
    }

    audioDevice_ = audioSource_->start();
    if (!audioDevice_) {
        stop();
        setError("Mikrofon tidak dapat dibuka.");
        return false;
    }
    status_ = "recording";
    lastError_.clear();
    emit statusChanged(status_);
    captureTimer_.start();
    return true;
}

void SpeechTranscriptionManager::stop()
{
    stopping_ = true;
    stopCapture();
    if (process_) {
        process_->closeWriteChannel();
        process_->waitForFinished(1500);
        if (process_->state() != QProcess::NotRunning) {
            process_->kill();
            process_->waitForFinished(1000);
        }
        process_->deleteLater();
        process_ = nullptr;
    }
    outputBuffer_.clear();
    status_ = "stopped";
    emit statusChanged(status_);
}

void SpeechTranscriptionManager::stopCapture()
{
    captureTimer_.stop();
    if (audioSource_) {
        audioSource_->stop();
        audioSource_->deleteLater();
        audioSource_ = nullptr;
        audioDevice_ = nullptr;
    }
    audioRemainder_.clear();
}

void SpeechTranscriptionManager::setError(const QString &message)
{
    status_ = "error";
    lastError_ = message;
    stopCapture();
    if (process_ && process_->state() != QProcess::NotRunning) {
        process_->closeWriteChannel();
    }
    emit statusChanged(status_, lastError_);
}

bool SpeechTranscriptionManager::isRunning() const
{
    return process_ && process_->state() != QProcess::NotRunning &&
        status_ == "recording";
}

QVariantMap SpeechTranscriptionManager::state() const
{
    return {
        {"status", status_},
        {"error", lastError_},
        {"running", isRunning()}
    };
}

void SpeechTranscriptionManager::captureAudio()
{
    if (!audioDevice_ || !process_) return;
    audioRemainder_.append(audioDevice_->readAll());
    const int frameBytes =
        audioFormat_.bytesPerSample() * audioFormat_.channelCount();
    if (frameBytes <= 0) return;
    const qsizetype completeBytes =
        audioRemainder_.size() - audioRemainder_.size() % frameBytes;
    if (completeBytes == 0) return;

    const QByteArray input = audioRemainder_.left(completeBytes);
    audioRemainder_.remove(0, completeBytes);
    QByteArray linear16;
    if (!convertSpeechAudioToLinear16(audioFormat_, input, &linear16)) {
        setError("Format audio mikrofon tidak dapat dikonversi.");
        return;
    }
    if (!linear16.isEmpty()) process_->write(linear16);
}

void SpeechTranscriptionManager::processOutput()
{
    if (!process_) return;
    outputBuffer_.append(process_->readAllStandardOutput());
    while (true) {
        const int newline = outputBuffer_.indexOf('\n');
        if (newline < 0) break;
        const QByteArray line = outputBuffer_.left(newline).trimmed();
        outputBuffer_.remove(0, newline + 1);
        if (line.isEmpty()) continue;
        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject()) continue;
        const QJsonObject message = document.object();
        const QString type = message.value("type").toString();
        if (type == "speech.caption") {
            emit captionReceived(message.toVariantMap());
        } else if (type == "speech.error") {
            setError(message.value("message").toString());
        } else if (type == "speech.started") {
            status_ = "recording";
            emit statusChanged(status_);
        } else if (type == "speech.stopped") {
            if (status_ != "error") {
                status_ = "stopped";
                stopCapture();
                emit statusChanged(status_);
            }
        }
    }
}

} // namespace jule
