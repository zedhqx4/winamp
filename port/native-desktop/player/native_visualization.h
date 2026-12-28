#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

class NativeVisualization {
public:
    static constexpr int SpectrumBands = 19;
    static constexpr int ClassicSpectrumBands = 75;
    static constexpr int OscilloscopeSamples = 75;
    static constexpr int InputFrames = 576;
    static constexpr int VisDataBytes = 576;

    NativeVisualization() = default;

    // Winamp's SAAddPCMData callback supplies a 576-frame block but does
    // not carry a frame-count parameter. The native input plugin calls it
    // only when at least this many post-DSP frames are available.
    void submitPcm(const void *pcm, int channels, int bitsPerSample);

    // Call from the UI thread. This consumes the most recent audio block
    // and updates the stable arrays exposed through the Host interface.
    void refresh();
    void clear();

    const float *spectrumData() const { return m_state.spectrum.data(); }
    const float *peakData() const { return m_state.peaks.data(); }
    const float *classicSpectrumData() const { return m_state.classicSpectrum.data(); }
    const float *classicPeakData() const { return m_state.classicPeaks.data(); }
    const float *oscData() const { return m_state.oscilloscope.data(); }
    const uint8_t *visSpectrumData(int channel) const { return m_state.visSpectrum[static_cast<size_t>(channel & 1)].data(); }
    const uint8_t *visWaveformData(int channel) const { return m_state.visWaveform[static_cast<size_t>(channel & 1)].data(); }
    float vuLeft() const { return m_state.vuLeft; }
    float vuRight() const { return m_state.vuRight; }
    float audioLevel() const { return m_state.audioLevel; }

private:
    struct Snapshot {
        std::array<float, SpectrumBands> spectrum{};
        std::array<float, SpectrumBands> peaks{};
        std::array<float, ClassicSpectrumBands> classicSpectrum{};
        std::array<float, ClassicSpectrumBands> classicPeaks{};
        std::array<float, OscilloscopeSamples> oscilloscope{};
        std::array<std::array<uint8_t, VisDataBytes>, 2> visSpectrum{};
        std::array<std::array<uint8_t, VisDataBytes>, 2> visWaveform{};
        float vuLeft = 0.0f;
        float vuRight = 0.0f;
        float audioLevel = 0.0f;
    };

    void decay();
    void analyze(const std::vector<int16_t> &samples, int channels);

    mutable std::mutex m_inputMutex;
    std::vector<int16_t> m_pendingSamples;
    int m_pendingChannels = 0;
    bool m_hasPending = false;

    // Only the UI thread writes or reads this stable snapshot.
    Snapshot m_state;
};
