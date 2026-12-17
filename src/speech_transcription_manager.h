#pragma once

#include <QObject>
#include <QAudioSource>
#include <QIODevice>
#include <QProcess>
#include <QTimer>

#include "speech_audio_converter.h"

namespace jule {

class SpeechTranscriptionManager final : public QObject
{
    Q_OBJECT

public:
    explicit SpeechTranscriptionManager(QObject *parent = nullptr);
    ~SpeechTranscriptionManager() override;

    bool start(const QString &apiKey, const QString &language = "id");
    void stop();
    bool isRunning() const;
    QVariantMap state() const;

signals:
    void captionReceived(const QVariantMap &caption);
    void statusChanged(const QString &status, const QString &message = {});

private slots:
    void captureAudio();
    void processOutput();

private:
    void stopCapture();
    void setError(const QString &message);

    QProcess *process_ = nullptr;
    QAudioSource *audioSource_ = nullptr;
    QIODevice *audioDevice_ = nullptr;
    QAudioFormat audioFormat_;
    QTimer captureTimer_;
    QByteArray outputBuffer_;
    QByteArray audioRemainder_;
    QString status_ = "stopped";
    QString lastError_;
    bool stopping_ = false;
};

} // namespace jule
