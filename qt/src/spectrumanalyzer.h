#pragma once

#include <QAudioFormat>
#include <QByteArray>
#include <QVector>

#include <array>
#include <complex>

class SpectrumAnalyzer final
{
public:
    static constexpr int FftSize = 1024;
    static constexpr int BandCount = 32;

    void configure(int sampleRate,
                   int channelCount,
                   QAudioFormat::SampleFormat sampleFormat);
    bool process(const QByteArray &pcm, QVector<float> *levels);
    void reset();

private:
    float readSample(const char *data) const;
    void calculateBands(QVector<float> *levels);
    static void fft(std::array<std::complex<float>, FftSize> &values);

    int m_sampleRate = 0;
    int m_channelCount = 0;
    int m_bytesPerSample = 0;
    QAudioFormat::SampleFormat m_sampleFormat = QAudioFormat::Unknown;
    std::array<float, FftSize> m_samples{};
    int m_filledSamples = 0;
};
