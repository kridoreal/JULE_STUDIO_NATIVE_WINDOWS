#include "speech_transcription_manager.h"

#include <QAudioFormat>
#include <QCoreApplication>
#include <QDir>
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
        format.setChannelCount(1);
        format.setSampleRate(16000);
        format.setSampleFormat(QAudioFormat::Int16);
    }
    audioSource_ = new QAudioSource(input, format, this);

    process_ = new QProcess(this);
    connect(process_, &QProcess::readyReadStandardOutput,
            this, &SpeechTranscriptionManager::processOutput);
    connect(process_, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
        status_ = "error";
        lastError_ = "Deepgram relay tidak dapat dijalankan.";
        emit statusChanged(status_, lastError_);
    });
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("DEEPGRAM_API_KEY", apiKey);
    environment.insert("DEEPGRAM_LANGUAGE",
                       language == "en-US" ? "en-US" : "id");
    process_->setProcessEnvironment(environment);
    const QString script = QDir(QCoreApplication::applicationDirPath())
        .filePath("speech-sidecar/deepgram_relay.js");
    process_->start("node", {script});
    if (!process_->waitForStarted(5000)) {
        status_ = "error";
        lastError_ = "Deepgram relay Node.js gagal dimulai.";
        emit statusChanged(status_, lastError_);
        stop();
        return false;
    }

    audioDevice_ = audioSource_->start();
    if (!audioDevice_) {
        status_ = "error";
        lastError_ = "Mikrofon tidak dapat dibuka.";
        emit statusChanged(status_, lastError_);
        stop();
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
    captureTimer_.stop();
    if (audioSource_) {
        audioSource_->stop();
        audioSource_->deleteLater();
        audioSource_ = nullptr;
        audioDevice_ = nullptr;
    }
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
    const QByteArray audio = audioDevice_->readAll();
    if (!audio.isEmpty()) process_->write(audio);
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
            status_ = "error";
            lastError_ = message.value("message").toString();
            emit statusChanged(status_, lastError_);
        } else if (type == "speech.started") {
            status_ = "recording";
            emit statusChanged(status_);
        } else if (type == "speech.stopped") {
            status_ = "stopped";
            emit statusChanged(status_);
        }
    }
}

} // namespace jule
