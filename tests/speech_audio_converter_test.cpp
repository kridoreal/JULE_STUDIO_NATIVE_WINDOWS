#include "speech_audio_converter.h"

#include <QtTest>

#include <cstring>

using namespace jule;

class SpeechAudioConverterTests final : public QObject
{
    Q_OBJECT

private slots:
    void convertsInt16ToLittleEndian();
    void convertsFloatSamplesAndClips();
    void rejectsMisalignedInput();
};

void SpeechAudioConverterTests::convertsInt16ToLittleEndian()
{
    QAudioFormat format;
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);

    const qint16 samples[] = {0x1234, -2};
    const QByteArray input(
        reinterpret_cast<const char *>(samples), sizeof(samples));
    QByteArray output;
    QVERIFY(convertSpeechAudioToLinear16(format, input, &output));
    QCOMPARE(output.toHex(), QByteArray("3412feff"));
}

void SpeechAudioConverterTests::convertsFloatSamplesAndClips()
{
    QAudioFormat format;
    format.setSampleRate(44100);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Float);

    const float samples[] = {0.5f, -0.5f, 1.5f};
    QByteArray input(reinterpret_cast<const char *>(samples), sizeof(samples));
    QByteArray output;
    QVERIFY(convertSpeechAudioToLinear16(format, input, &output));
    QCOMPARE(output.toHex(), QByteArray("004000c0ff7f"));
}

void SpeechAudioConverterTests::rejectsMisalignedInput()
{
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);

    QByteArray output;
    QVERIFY(!convertSpeechAudioToLinear16(format, QByteArray(3, '\0'), &output));
}

QTEST_APPLESS_MAIN(SpeechAudioConverterTests)

#include "speech_audio_converter_test.moc"
