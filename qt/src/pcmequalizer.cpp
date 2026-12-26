#include "pcmequalizer.h"

#include <QMutexLocker>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace {
constexpr std::array<float, EqualizerSettings::BandCount> BandFrequencies{
    31.25f, 62.5f, 125.0f, 250.0f, 500.0f,
    1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};
constexpr float BandQ = 1.41421356237f;
constexpr float Pi = 3.14159265358979323846f;

float finiteOrZero(float value)
{
    return std::isfinite(value) ? value : 0.0f;
}

float clampUnit(float value)
{
    return std::clamp(finiteOrZero(value), -1.0f, 1.0f);
}
}

bool EqualizerSettings::operator==(const EqualizerSettings &other) const
{
    return enabled == other.enabled
        && preampDb == other.preampDb
        && bandsDb == other.bandsDb;
}

bool EqualizerSettings::operator!=(const EqualizerSettings &other) const
{
    return !(*this == other);
}

void PcmEqualizer::configure(int sampleRate,
                             int channelCount,
                             QAudioFormat::SampleFormat sampleFormat)
{
    QMutexLocker locker(&m_mutex);
    if (sampleRate <= 0 || channelCount <= 0
        || (sampleFormat != QAudioFormat::UInt8
            && sampleFormat != QAudioFormat::Int16
            && sampleFormat != QAudioFormat::Int32
            && sampleFormat != QAudioFormat::Float)) {
        m_sampleRate = 0;
        m_channelCount = 0;
        m_bytesPerSample = 0;
        m_sampleFormat = QAudioFormat::Unknown;
        m_states.clear();
        m_coefficients = {};
        m_preampLinear = 1.0f;
        return;
    }

    m_sampleRate = sampleRate;
    m_channelCount = channelCount;
    m_sampleFormat = sampleFormat;

    switch (sampleFormat) {
    case QAudioFormat::UInt8: m_bytesPerSample = 1; break;
    case QAudioFormat::Int16: m_bytesPerSample = 2; break;
    case QAudioFormat::Int32:
    case QAudioFormat::Float: m_bytesPerSample = 4; break;
    case QAudioFormat::Unknown:
    default: m_bytesPerSample = 0; break;
    }

    m_states.assign(static_cast<size_t>(m_channelCount * EqualizerSettings::BandCount), {});
    rebuildFilters();
}

void PcmEqualizer::setSettings(const EqualizerSettings &settings)
{
    QMutexLocker locker(&m_mutex);
    m_settings.enabled = settings.enabled;
    m_settings.preampDb = clampGain(settings.preampDb);
    for (int i = 0; i < EqualizerSettings::BandCount; ++i)
        m_settings.bandsDb[static_cast<size_t>(i)] =
            clampGain(settings.bandsDb[static_cast<size_t>(i)]);
    rebuildFilters();
    std::fill(m_states.begin(), m_states.end(), FilterState{});
}

EqualizerSettings PcmEqualizer::settings() const
{
    QMutexLocker locker(&m_mutex);
    return m_settings;
}

void PcmEqualizer::rebuildFilters()
{
    m_preampLinear = std::pow(10.0f, m_settings.preampDb / 20.0f);

    for (int band = 0; band < EqualizerSettings::BandCount; ++band) {
        Coefficients &coeff = m_coefficients[static_cast<size_t>(band)];
        coeff = {};

        const float gainDb = m_settings.bandsDb[static_cast<size_t>(band)];
        if (std::abs(gainDb) < 0.0001f || m_sampleRate <= 0)
            continue;

        const float frequency = BandFrequencies[static_cast<size_t>(band)];
        const float nyquistLimit = static_cast<float>(m_sampleRate) * 0.45f;
        if (frequency >= nyquistLimit)
            continue;

        const float amplitude = std::pow(10.0f, gainDb / 40.0f);
        const float omega = 2.0f * Pi * frequency / static_cast<float>(m_sampleRate);
        const float cosine = std::cos(omega);
        const float alpha = std::sin(omega) / (2.0f * BandQ);
        const float a0 = 1.0f + alpha / amplitude;

        if (std::abs(a0) < std::numeric_limits<float>::epsilon())
            continue;

        coeff.b0 = (1.0f + alpha * amplitude) / a0;
        coeff.b1 = (-2.0f * cosine) / a0;
        coeff.b2 = (1.0f - alpha * amplitude) / a0;
        coeff.a1 = (-2.0f * cosine) / a0;
        coeff.a2 = (1.0f - alpha / amplitude) / a0;
        coeff.active = true;
    }
}

float PcmEqualizer::processSample(float sample, int channel)
{
    float output = finiteOrZero(sample) * m_preampLinear;
    if (!m_settings.enabled)
        return output;

    for (int band = 0; band < EqualizerSettings::BandCount; ++band) {
        if (m_coefficients[static_cast<size_t>(band)].active)
            output = processBiquad(output, band, channel);
    }
    return output;
}

float PcmEqualizer::processBiquad(float sample, int band, int channel)
{
    const Coefficients &coeff = m_coefficients[static_cast<size_t>(band)];
    const size_t stateIndex = static_cast<size_t>(
        band * m_channelCount + channel);
    FilterState &state = m_states[stateIndex];

    const float output = coeff.b0 * sample + state.z1;
    state.z1 = coeff.b1 * sample - coeff.a1 * output + state.z2;
    state.z2 = coeff.b2 * sample - coeff.a2 * output;

    if (std::abs(state.z1) < 1.0e-20f)
        state.z1 = 0.0f;
    if (std::abs(state.z2) < 1.0e-20f)
        state.z2 = 0.0f;

    return output;
}

float PcmEqualizer::clampGain(float gainDb)
{
    return std::clamp(finiteOrZero(gainDb), -12.0f, 12.0f);
}

void PcmEqualizer::process(QByteArray &pcm)
{
    QMutexLocker locker(&m_mutex);
    if (!m_settings.enabled || m_bytesPerSample <= 0
        || m_channelCount <= 0 || m_sampleRate <= 0 || pcm.isEmpty()) {
        return;
    }

    const int bytesPerFrame = m_bytesPerSample * m_channelCount;
    if (bytesPerFrame <= 0)
        return;

    const qsizetype completeBytes =
        (pcm.size() / bytesPerFrame) * bytesPerFrame;
    if (completeBytes <= 0)
        return;

    const qsizetype sampleCount = completeBytes / m_bytesPerSample;
    switch (m_sampleFormat) {
    case QAudioFormat::UInt8: {
        auto *samples = reinterpret_cast<uint8_t *>(pcm.data());
        for (qsizetype i = 0; i < sampleCount; ++i) {
            const int channel = static_cast<int>(i % m_channelCount);
            const float input = (static_cast<int>(samples[i]) - 128) / 128.0f;
            const float output = clampUnit(processSample(input, channel));
            const int converted = static_cast<int>(std::lrint(output * 128.0f + 128.0f));
            samples[i] = static_cast<uint8_t>(std::clamp(converted, 0, 255));
        }
        break;
    }
    case QAudioFormat::Int16: {
        auto *samples = reinterpret_cast<int16_t *>(pcm.data());
        for (qsizetype i = 0; i < sampleCount; ++i) {
            const int channel = static_cast<int>(i % m_channelCount);
            const float input = static_cast<float>(samples[i]) / 32768.0f;
            const float output = clampUnit(processSample(input, channel));
            const long converted = std::lrint(output * 32768.0f);
            samples[i] = static_cast<int16_t>(
                std::clamp(converted, -32768L, 32767L));
        }
        break;
    }
    case QAudioFormat::Int32: {
        auto *samples = reinterpret_cast<int32_t *>(pcm.data());
        constexpr double Scale = 2147483648.0;
        for (qsizetype i = 0; i < sampleCount; ++i) {
            const int channel = static_cast<int>(i % m_channelCount);
            const float input = static_cast<float>(static_cast<double>(samples[i]) / Scale);
            const float output = clampUnit(processSample(input, channel));
            const double converted = std::round(static_cast<double>(output) * Scale);
            samples[i] = static_cast<int32_t>(std::clamp(
                converted, -Scale, Scale - 1.0));
        }
        break;
    }
    case QAudioFormat::Float: {
        auto *samples = reinterpret_cast<float *>(pcm.data());
        for (qsizetype i = 0; i < sampleCount; ++i) {
            const int channel = static_cast<int>(i % m_channelCount);
            samples[i] = clampUnit(processSample(samples[i], channel));
        }
        break;
    }
    case QAudioFormat::Unknown:
    default:
        break;
    }
}
