#pragma once

#include <QAudioFormat>
#include <QByteArray>
#include <QMutex>

#include <array>
#include <vector>

struct EqualizerSettings
{
    static constexpr int BandCount = 10;

    bool enabled = false;
    float preampDb = 0.0f;
    std::array<float, BandCount> bandsDb{};

    bool operator==(const EqualizerSettings &other) const;
    bool operator!=(const EqualizerSettings &other) const;
};

class PcmEqualizer final
{
public:
    PcmEqualizer() = default;

    void configure(int sampleRate,
                   int channelCount,
                   QAudioFormat::SampleFormat sampleFormat);
    void setSettings(const EqualizerSettings &settings);
    EqualizerSettings settings() const;
    void process(QByteArray &pcm);

private:
    struct Coefficients
    {
        float b0 = 1.0f;
        float b1 = 0.0f;
        float b2 = 0.0f;
        float a1 = 0.0f;
        float a2 = 0.0f;
        bool active = false;
    };

    struct FilterState
    {
        float z1 = 0.0f;
        float z2 = 0.0f;
    };

    void rebuildFilters();
    float processSample(float sample, int channel);
    float processBiquad(float sample, int band, int channel);
    static float clampGain(float gainDb);

    mutable QMutex m_mutex;
    EqualizerSettings m_settings;
    std::array<Coefficients, EqualizerSettings::BandCount> m_coefficients{};
    std::vector<FilterState> m_states;

    int m_sampleRate = 0;
    int m_channelCount = 0;
    int m_bytesPerSample = 0;
    QAudioFormat::SampleFormat m_sampleFormat = QAudioFormat::Unknown;
    float m_preampLinear = 1.0f;
};
