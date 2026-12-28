#include "native_visualization.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
bool finiteUnit(const float *values, int count)
{
    for (int i = 0; i < count; ++i)
        if (!std::isfinite(values[i]) || values[i] < 0.0f || values[i] > 1.0f)
            return false;
    return true;
}
}

int main()
{
    NativeVisualization visualization;
    std::vector<int16_t> samples(static_cast<size_t>(NativeVisualization::InputFrames) * 2);
    constexpr double pi = 3.14159265358979323846;
    for (int frame = 0; frame < NativeVisualization::InputFrames; ++frame) {
        const double phase = 2.0 * pi * 1000.0 * frame / 44100.0;
        const int16_t left = static_cast<int16_t>(std::sin(phase) * 12000.0);
        const int16_t right = static_cast<int16_t>(std::sin(phase) * 6000.0);
        samples[static_cast<size_t>(frame) * 2] = left;
        samples[static_cast<size_t>(frame) * 2 + 1] = right;
    }

    visualization.submitPcm(samples.data(), 2, 16);
    visualization.refresh();
    if (std::abs(visualization.vuLeft() - (12000.0f / 32768.0f / std::sqrt(2.0f))) > 0.02f)
        return fail("left-channel VU RMS");
    if (std::abs(visualization.vuRight() - (6000.0f / 32768.0f / std::sqrt(2.0f))) > 0.02f)
        return fail("right-channel VU RMS");
    if (visualization.audioLevel() <= 0.05f)
        return fail("overall audio RMS level");
    if (!finiteUnit(visualization.spectrumData(), NativeVisualization::SpectrumBands)
        || !finiteUnit(visualization.peakData(), NativeVisualization::SpectrumBands))
        return fail("Modern spectrum and peak data must be finite and normalized");
    if (!finiteUnit(visualization.classicSpectrumData(), NativeVisualization::ClassicSpectrumBands)
        || !finiteUnit(visualization.classicPeakData(), NativeVisualization::ClassicSpectrumBands))
        return fail("Classic 75-band spectrum and peak data must be finite and normalized");
    if (!std::isfinite(visualization.oscData()[0])
        || std::abs(visualization.oscData()[20]) > 1.0f)
        return fail("oscilloscope samples stay within [-1, 1]");

    bool hasModernSpectrum = false;
    for (int i = 0; i < NativeVisualization::SpectrumBands; ++i)
        hasModernSpectrum = hasModernSpectrum || visualization.spectrumData()[i] > 0.05f;
    if (!hasModernSpectrum)
        return fail("Modern spectrum FFT should detect the input tone");

    bool hasClassicSpectrum = false;
    for (int i = 0; i < NativeVisualization::ClassicSpectrumBands; ++i)
        hasClassicSpectrum = hasClassicSpectrum || visualization.classicSpectrumData()[i] > 0.05f;
    if (!hasClassicSpectrum)
        return fail("Classic 75-band FFT should detect the input tone");

    visualization.submitPcm(samples.data(), 2, 16);
    visualization.refresh();
    visualization.clear();
    visualization.refresh();
    if (visualization.audioLevel() != 0.0f || visualization.vuLeft() != 0.0f || visualization.vuRight() != 0.0f)
        return fail("clear resets visualization snapshot");
    if (visualization.classicSpectrumData()[30] != 0.0f)
        return fail("clear resets classic spectrum state");

    visualization.submitPcm(samples.data(), 0, 16);
    visualization.refresh();
    if (visualization.audioLevel() != 0.0f)
        return fail("invalid PCM input is ignored");
    std::puts("Native visualization tests passed: Modern 19-band, classic 75-band, peaks, VU and oscilloscope.");
    return 0;
}
