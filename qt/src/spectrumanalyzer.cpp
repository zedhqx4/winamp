#include "spectrumanalyzer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {
constexpr float Pi = 3.14159265358979323846f;
constexpr float MinimumFrequency = 40.0f;
constexpr float MaximumFrequency = 16000.0f;
constexpr float FloorDb = -60.0f;
}

void SpectrumAnalyzer::configure(int sampleRate,
                                 int channelCount,
                                 QAudioFormat::SampleFormat sampleFormat)
{
    m_sampleRate = sampleRate;
    m_channelCount = channelCount;
    m_sampleFormat = sampleFormat;
    m_filledSamples = 0;
    m_samples.fill(0.0f);

    switch (sampleFormat) {
    case QAudioFormat::UInt8: m_bytesPerSample = 1; break;
    case QAudioFormat::Int16: m_bytesPerSample = 2; break;
    case QAudioFormat::Int32:
    case QAudioFormat::Float: m_bytesPerSample = 4; break;
    case QAudioFormat::Unknown:
    default: m_bytesPerSample = 0; break;
    }

    if (sampleRate <= 0 || channelCount <= 0)
        m_bytesPerSample = 0;
}

void SpectrumAnalyzer::reset()
{
    m_samples.fill(0.0f);
    m_filledSamples = 0;
}

bool SpectrumAnalyzer::process(const QByteArray &pcm, QVector<float> *levels)
{
    if (!levels || m_bytesPerSample <= 0 || m_channelCount <= 0 || pcm.isEmpty())
        return false;

    const int bytesPerFrame = m_bytesPerSample * m_channelCount;
    if (bytesPerFrame <= 0)
        return false;

    const qsizetype completeBytes =
        (pcm.size() / bytesPerFrame) * bytesPerFrame;
    const qsizetype frameCount = completeBytes / bytesPerFrame;
    bool updated = false;

    for (qsizetype frame = 0; frame < frameCount; ++frame) {
        float mono = 0.0f;
        const char *frameData = pcm.constData() + frame * bytesPerFrame;
        for (int channel = 0; channel < m_channelCount; ++channel)
            mono += readSample(frameData + channel * m_bytesPerSample);

        mono /= static_cast<float>(m_channelCount);
        m_samples[static_cast<size_t>(m_filledSamples++)] =
            std::clamp(std::isfinite(mono) ? mono : 0.0f, -1.0f, 1.0f);

        if (m_filledSamples == FftSize) {
            calculateBands(levels);
            constexpr int Overlap = FftSize / 2;
            std::move(m_samples.begin() + Overlap, m_samples.end(), m_samples.begin());
            m_filledSamples = Overlap;
            updated = true;
        }
    }

    return updated;
}

float SpectrumAnalyzer::readSample(const char *data) const
{
    switch (m_sampleFormat) {
    case QAudioFormat::UInt8: {
        const auto sample = *reinterpret_cast<const uint8_t *>(data);
        return (static_cast<int>(sample) - 128) / 128.0f;
    }
    case QAudioFormat::Int16: {
        const auto sample = *reinterpret_cast<const int16_t *>(data);
        return static_cast<float>(sample) / 32768.0f;
    }
    case QAudioFormat::Int32: {
        const auto sample = *reinterpret_cast<const int32_t *>(data);
        return static_cast<float>(static_cast<double>(sample) / 2147483648.0);
    }
    case QAudioFormat::Float:
        return *reinterpret_cast<const float *>(data);
    case QAudioFormat::Unknown:
    default:
        return 0.0f;
    }
}

void SpectrumAnalyzer::calculateBands(QVector<float> *levels)
{
    std::array<std::complex<float>, FftSize> values{};
    for (int i = 0; i < FftSize; ++i) {
        const float window = 0.5f - 0.5f * std::cos(
            2.0f * Pi * static_cast<float>(i) / static_cast<float>(FftSize - 1));
        values[static_cast<size_t>(i)] =
            std::complex<float>(m_samples[static_cast<size_t>(i)] * window, 0.0f);
    }
    fft(values);

    levels->resize(BandCount);
    const float nyquist = static_cast<float>(m_sampleRate) * 0.5f;
    const float upperFrequency = std::min(MaximumFrequency, nyquist * 0.9f);
    if (upperFrequency <= MinimumFrequency) {
        std::fill(levels->begin(), levels->end(), 0.0f);
        return;
    }

    const float ratio = std::pow(upperFrequency / MinimumFrequency,
                                 1.0f / static_cast<float>(BandCount));

    for (int band = 0; band < BandCount; ++band) {
        const float lowFrequency = MinimumFrequency
            * std::pow(ratio, static_cast<float>(band));
        const float highFrequency = MinimumFrequency
            * std::pow(ratio, static_cast<float>(band + 1));

        const int lowBin = std::clamp(
            static_cast<int>(std::floor(lowFrequency * FftSize / m_sampleRate)),
            1, FftSize / 2 - 1);
        const int highBin = std::clamp(
            static_cast<int>(std::ceil(highFrequency * FftSize / m_sampleRate)),
            lowBin + 1, FftSize / 2);

        float peak = 0.0f;
        for (int bin = lowBin; bin < highBin; ++bin) {
            const float magnitude = std::abs(values[static_cast<size_t>(bin)])
                * (4.0f / static_cast<float>(FftSize));
            peak = std::max(peak, magnitude);
        }

        const float db = peak > 0.0f
            ? 20.0f * std::log10(peak)
            : FloorDb;
        (*levels)[band] = std::clamp((db - FloorDb) / -FloorDb, 0.0f, 1.0f);
    }
}

void SpectrumAnalyzer::fft(std::array<std::complex<float>, FftSize> &values)
{
    for (int i = 1, j = 0; i < FftSize; ++i) {
        int bit = FftSize >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;

        if (i < j)
            std::swap(values[static_cast<size_t>(i)], values[static_cast<size_t>(j)]);
    }

    for (int length = 2; length <= FftSize; length <<= 1) {
        const float angle = -2.0f * Pi / static_cast<float>(length);
        const std::complex<float> root(std::cos(angle), std::sin(angle));
        const int halfLength = length >> 1;

        for (int start = 0; start < FftSize; start += length) {
            std::complex<float> twiddle(1.0f, 0.0f);
            for (int offset = 0; offset < halfLength; ++offset) {
                const size_t evenIndex = static_cast<size_t>(start + offset);
                const size_t oddIndex = static_cast<size_t>(start + offset + halfLength);
                const std::complex<float> even = values[evenIndex];
                const std::complex<float> odd = values[oddIndex] * twiddle;
                values[evenIndex] = even + odd;
                values[oddIndex] = even - odd;
                twiddle *= root;
            }
        }
    }
}
