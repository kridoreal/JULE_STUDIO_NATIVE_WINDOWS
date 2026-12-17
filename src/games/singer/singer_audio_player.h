#pragma once

#include "windows_sapi_tts.h"

#include <QAudioOutput>
#include <QBuffer>
#include <QMediaPlayer>
#include <QObject>

#include <functional>

namespace jule::games {

class SingerAudioPlayer final : public QObject
{
    Q_OBJECT

public:
    using Completion = std::function<void()>;

    explicit SingerAudioPlayer(WindowsSapiTts &sapi, QObject *parent = nullptr);
    ~SingerAudioPlayer() override;

    void speak(
        const QString &text,
        const QString &voice,
        double rate,
        double volume,
        Completion completion);
    void pause();
    void resume();
    void stop();

signals:
    void playbackFailed(const QString &message);

private:
    void finish(bool success, const QString &error = {});

    WindowsSapiTts &sapi_;
    QBuffer audioBuffer_;
    QAudioOutput audioOutput_;
    QMediaPlayer player_;
    Completion completion_;
    quint64 generation_ = 0;
    bool paused_ = false;
    bool ready_ = false;
};

} // namespace jule::games
