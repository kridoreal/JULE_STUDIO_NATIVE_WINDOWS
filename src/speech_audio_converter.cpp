#include "speech_audio_converter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace jule {
namespace {

template<typename T>
T readSample(const char *data)
{
    T value{};
    std::memcpy(&value, data, sizeof(value));
    return value;
}

void appendLinear16(QByteArray *output, qint16 sample)
{
    const quint16 bits = static_cast<quint16>(sample);
    output->append(static_cast<char>(bits & 0xff));
    output->append(static_cast<char>((bits >> 8) & 0xff));
}

qint16 convertSample(const char *data, const QAudioFormat &format)
{
    switch (format.sampleFormat()) {
    case QAudioFormat::UInt8:
        return static_cast<qint16>(
            (static_cast<int>(static_cast<quint8>(data[0])) - 128) * 256);
    case QAudioFormat::Int16:
        return readSample<qint16>(data);
    case QAudioFormat::Int32:
        return static_cast<qint16>(readSample<qint32>(data) / 65536);
    case QAudioFormat::Float: {
        float value = readSample<float>(data);
        if (!std::isfinite(value)) return 0;
        value = std::clamp(value, -1.0f, 1.0f);
        const double scale = value < 0.0f ? 32768.0 : 32767.0;
        return static_cast<qint16>(std::lround(value * scale));
    }
    case QAudioFormat::Unknown:
        break;
    }
    return 0;
}

} // namespace

bool canConvertSpeechAudioFormat(const QAudioFormat &format)
{
    if (!format.isValid() || format.channelCount() < 1 ||
        format.channelCount() > 8 || format.sampleRate() < 8000 ||
        format.sampleRate() > 48000) {
        return false;
    }

    switch (format.sampleFormat()) {
    case QAudioFormat::UInt8:
    case QAudioFormat::Int16:
    case QAudioFormat::Int32:
    case QAudioFormat::Float:
        return true;
    case QAudioFormat::Unknown:
        return false;
    }
    return false;
}

bool convertSpeechAudioToLinear16(
    const QAudioFormat &format,
    const QByteArray &input,
    QByteArray *output)
{
    if (!output || !canConvertSpeechAudioFormat(format)) return false;
    const int bytesPerSample = format.bytesPerSample();
    const int frameBytes = bytesPerSample * format.channelCount();
    if (bytesPerSample <= 0 || frameBytes <= 0 ||
        input.size() % frameBytes != 0) {
        return false;
    }

    output->clear();
    output->reserve(input.size() / bytesPerSample * 2);
    for (qsizetype offset = 0; offset < input.size(); offset += bytesPerSample) {
        appendLinear16(output, convertSample(input.constData() + offset, format));
    }
    return true;
}

} // namespace jule
