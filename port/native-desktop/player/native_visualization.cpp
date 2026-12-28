#include "native_visualization.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace {
constexpr size_t kFftSize = 512;
constexpr double kPi = 3.141592653589793238462643383279502884;

void forwardRadix2(std::array<std::complex<double>, kFftSize> &values)
{
    size_t reversed = 0;
    for (size_t i = 1; i < kFftSize; ++i) {
        size_t bit = kFftSize >> 1;
        while (reversed & bit) {
            reversed ^= bit;
            bit >>= 1;
        }
        reversed ^= bit;
        if (i < reversed)
            std::swap(values[i], values[reversed]);
    }

    for (size_t span = 2; span <= kFftSize; span <<= 1) {
        const size_t half = span >> 1;
        const double angle = -2.0 * kPi / static_cast<double>(span);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (size_t base = 0; base < kFftSize; base += span) {
            std::complex<double> twiddle(1.0, 0.0);
            for (size_t offset = 0; offset < half; ++offset) {
                const auto even = values[base + offset];
                const auto odd = values[base + offset + half] * twiddle;
                values[base + offset] = even + odd;
                values[base + offset + half] = even - odd;
                twiddle *= step;
            }
        }
    }
}

float clampUnit(double value)
{
    if (!std::isfinite(value))
        return 0.0f;
    return static_cast<float>(std::clamp(value, 0.0, 1.0));
void fillVisChannel(const std::vector<int16_t> &samples, int channels, int channel,
                    std::array<uint8_t, 576> &spectrum, std::array<uint8_t, 576> &waveform)
{
    const int sourceChannel = std::min(channel, channels - 1);
    auto highByte = [&](size_t frame) -> int {
        const int16_t sample = samples[frame * static_cast<size_t>(channels) + static_cast<size_t>(sourceChannel)];
        return static_cast<int8_t>(sample >> 8);
    };

    for (size_t frame = 0; frame < 576; ++frame)
        waveform[frame] = static_cast<uint8_t>(highByte(frame));

    std::array<std::complex<double>, 512> bins{};
    double previousInput = 0.0;
    double previousOutput = 0.0;
    for (size_t i = 0; i < 512; ++i) {
        const double input = static_cast<double>(highByte(64 + i));
        const double filtered = input - previousInput + 0.99 * previousOutput;
        previousInput = input;
        previousOutput = filtered;
        const double window = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / 511.0);
        bins[i] = std::complex<double>(filtered * window, 0.0);
    }
    forwardRadix2(bins);

    double last = 0.0;
    size_t offset = 0;
    for (size_t bin = 0; bin < 256; ++bin) {
        const double magnitude = std::clamp(std::abs(bins[bin]) / 16.0, 0.0, 255.0);
        const double average = (magnitude + last) / 2.0;
        spectrum[offset++] = static_cast<uint8_t>(std::lround(average));
        spectrum[offset++] = static_cast<uint8_t>(std::lround(magnitude));
        last = magnitude;
    }
    while (offset < spectrum.size()) {
        last *= 0.5;
        spectrum[offset++] = static_cast<uint8_t>(std::lround(last));
    }
}
}
} // namespace

void NativeVisualization::submitPcm(const void *pcm, int channels, int bitsPerSample)
{
    if (!pcm || channels < 1 || channels > 8 || bitsPerSample != 16)
        return;

    const auto *samples = static_cast<const int16_t *>(pcm);
    std::vector<int16_t> copy;
    try {
        copy.assign(samples, samples + static_cast<size_t>(InputFrames) * static_cast<size_t>(channels));
    } catch (...) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_inputMutex);
    m_pendingSamples.swap(copy);
    m_pendingChannels = channels;
    m_hasPending = true;
}

void NativeVisualization::refresh()
{
    std::vector<int16_t> samples;
    int channels = 0;
    {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        if (m_hasPending) {
            samples.swap(m_pendingSamples);
            channels = m_pendingChannels;
            m_hasPending = false;
        }
    }

    if (channels > 0 && !samples.empty())
        analyze(samples, channels);
    else
        decay();
}

void NativeVisualization::clear()
{
    {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        m_pendingSamples.clear();
        m_pendingChannels = 0;
        m_hasPending = false;
    }
    m_state = {};
}

void NativeVisualization::decay()
{
    for (float &value : m_state.spectrum)
        value *= 0.78f;
    for (size_t i = 0; i < m_state.peaks.size(); ++i)
        m_state.peaks[i] = std::max(m_state.spectrum[i], m_state.peaks[i] * 0.94f);
    for (size_t i = 0; i < m_state.classicSpectrum.size(); ++i) {
        m_state.classicSpectrum[i] *= 0.78f;
        m_state.classicPeaks[i] = std::max(m_state.classicSpectrum[i], m_state.classicPeaks[i] * 0.94f);
    }
    m_state.vuLeft *= 0.88f;
    m_state.vuRight *= 0.88f;
    m_state.audioLevel = std::max(m_state.vuLeft, m_state.vuRight);
    for (float &sample : m_state.oscilloscope)
        sample *= 0.80f;
}

void NativeVisualization::analyze(const std::vector<int16_t> &samples, int channels)
{
    if (channels < 1 || channels > 8 || samples.size() < static_cast<size_t>(InputFrames) * static_cast<size_t>(channels)) {
        decay();
        return;
    }

    double leftSquares = 0.0;
    double rightSquares = 0.0;
    for (int frame = 0; frame < InputFrames; ++frame) {
        const double left = static_cast<double>(samples[static_cast<size_t>(frame) * channels]) / 32768.0;
        const double right = channels > 1
            ? static_cast<double>(samples[static_cast<size_t>(frame) * channels + 1]) / 32768.0
            : left;
        leftSquares += left * left;
        rightSquares += right * right;
    }
    m_state.vuLeft = clampUnit(std::sqrt(leftSquares / InputFrames));
    m_state.vuRight = clampUnit(std::sqrt(rightSquares / InputFrames));
    m_state.audioLevel = clampUnit(std::sqrt((leftSquares + rightSquares) / (2.0 * InputFrames)));

    for (int i = 0; i < OscilloscopeSamples; ++i) {
        const size_t frame = static_cast<size_t>(i) * (InputFrames - 1) / (OscilloscopeSamples - 1);
        double mono = 0.0;
        for (int channel = 0; channel < channels; ++channel)
            mono += static_cast<double>(samples[frame * static_cast<size_t>(channels) + static_cast<size_t>(channel)]) / 32768.0;
        mono /= channels;
        m_state.oscilloscope[static_cast<size_t>(i)] = static_cast<float>(std::clamp(mono, -1.0, 1.0));
    }

    std::array<std::complex<double>, kFftSize> bins{};
    double windowSum = 0.0;
    for (size_t i = 0; i < kFftSize; ++i) {
        const double phase = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(kFftSize - 1);
        const double window = 0.5 - 0.5 * std::cos(phase);
        double mono = 0.0;
        const size_t frame = static_cast<size_t>(InputFrames - static_cast<int>(kFftSize)) + i;
        for (int channel = 0; channel < channels; ++channel)
            mono += static_cast<double>(samples[frame * static_cast<size_t>(channels) + static_cast<size_t>(channel)]) / 32768.0;
        mono /= channels;
        bins[i] = std::complex<double>(mono * window, 0.0);
        windowSum += window;
    }
    forwardRadix2(bins);

    for (int band = 0; band < SpectrumBands; ++band) {
        const double lowEdge = std::pow(256.0, static_cast<double>(band) / SpectrumBands);
        const double highEdge = std::pow(256.0, static_cast<double>(band + 1) / SpectrumBands);
        const size_t lowBin = std::clamp<size_t>(static_cast<size_t>(std::floor(lowEdge)), 1, kFftSize / 2 - 1);
        const size_t highBin = std::clamp<size_t>(static_cast<size_t>(std::ceil(highEdge)), lowBin + 1, kFftSize / 2);
        double magnitude = 0.0;
        for (size_t bin = lowBin; bin < highBin; ++bin)
            magnitude = std::max(magnitude, std::abs(bins[bin]) * 2.0 / windowSum);
        const float level = clampUnit(magnitude);
        m_state.spectrum[static_cast<size_t>(band)] = level;
        m_state.peaks[static_cast<size_t>(band)] = std::max(level, m_state.peaks[static_cast<size_t>(band)] * 0.94f);
    }

    // Match classic_vis.cpp's 75-column, 12-tone logarithmic frequency warp.
    const double classicScale = 255.0 / std::pow(2.0, 75.0 / 12.0);
    for (int band = 0; band < ClassicSpectrumBands; ++band) {
        const double low = 1.0 + (std::pow(2.0, static_cast<double>(band) / 12.0) - 1.0) * classicScale;
        const double high = 1.0 + (std::pow(2.0, static_cast<double>(band + 1) / 12.0) - 1.0) * classicScale;
        const size_t first = std::clamp<size_t>(static_cast<size_t>(std::floor(low)), 1, kFftSize / 2 - 1);
        const size_t last = std::clamp<size_t>(static_cast<size_t>(std::ceil(high)), first + 1, kFftSize / 2);
        double magnitude = 0.0;
        for (size_t bin = first; bin < last; ++bin)
            magnitude = std::max(magnitude, std::abs(bins[bin]) * 2.0 / windowSum);
        const float level = clampUnit(magnitude * 3.0);
        const size_t index = static_cast<size_t>(band);
        m_state.classicSpectrum[index] = level;
        m_state.classicPeaks[index] = std::max(level, m_state.classicPeaks[index] * 0.94f);
    }

    // The original VIS.H ABI takes two 576-byte channels of 8-bit spectrum
    // and waveform data, separate from the Modern/skin floating-point arrays.
    fillVisChannel(samples, channels, 0, m_state.visSpectrum[0], m_state.visWaveform[0]);
    fillVisChannel(samples, channels, 1, m_state.visSpectrum[1], m_state.visWaveform[1]);
}
