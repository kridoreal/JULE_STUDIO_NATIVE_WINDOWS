#pragma once

#include <QAudioFormat>
#include <QByteArray>

namespace jule {

bool canConvertSpeechAudioFormat(const QAudioFormat &format);
bool convertSpeechAudioToLinear16(
    const QAudioFormat &format,
    const QByteArray &input,
    QByteArray *output);

} // namespace jule
