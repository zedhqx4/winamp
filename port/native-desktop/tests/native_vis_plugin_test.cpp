#include "native_vis_plugin.h"
#include "native_module.h"

#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

namespace {
using GetFixtureState = int (WINAMP_PLUGIN_CALL *)(void);
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the native visualization fixture path");

    char loaderError[512] = {};
    winamp_native_module *inspection = nullptr;
    if (winamp_native_module_open(argv[1], &inspection, loaderError, sizeof(loaderError)) != 0)
        return fail(loaderError);
    auto state = reinterpret_cast<GetFixtureState>(
        winamp_native_module_symbol(inspection, "nativeVisFixtureState", loaderError, sizeof(loaderError)));
    if (!state) { winamp_native_module_close(inspection); return fail(loaderError); }

    std::vector<NativeVisPlugin::ModuleInfo> modules;
    std::string error;
    if (!NativeVisPlugin::enumerate(argv[1], nullptr, &modules, &error)
        || modules.size() != 1 || modules[0].index != 0
        || modules[0].description != "Native visualization fixture") {
        winamp_native_module_close(inspection);
        return fail("Visualization module enumeration");
    }

    NativeVisualization visualization;
    std::vector<int16_t> samples(static_cast<size_t>(NativeVisualization::InputFrames) * 2);
    constexpr double pi = 3.14159265358979323846;
    for (int frame = 0; frame < NativeVisualization::InputFrames; ++frame) {
        const double phase = 2.0 * pi * 997.0 * frame / 44100.0;
        samples[static_cast<size_t>(frame) * 2] = static_cast<int16_t>(std::sin(phase) * 12000.0);
        samples[static_cast<size_t>(frame) * 2 + 1] = static_cast<int16_t>(std::sin(phase * 1.2) * 9000.0);
    }
    visualization.submitPcm(samples.data(), 2, 16);
    visualization.refresh();

    NativeVisPlugin plugin;
    if (!plugin.load(argv[1], 0, nullptr, 44100, 2, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        winamp_native_module_close(inspection);
        return fail("Native visualization module failed to initialize");
    }
    if (!plugin.render(visualization) || plugin.renderCount() != 1 || (state() & 9) != 9) {
        plugin.unload(); winamp_native_module_close(inspection);
        return fail("Visualization Render receives Winamp 576-byte spectrum/waveform data");
    }
    plugin.configure();
    if ((state() & 3) != 3) { plugin.unload(); winamp_native_module_close(inspection); return fail("Visualization Config callback"); }
    plugin.unload();
    if ((state() & 7) != 7) { winamp_native_module_close(inspection); return fail("Visualization Quit callback"); }

    winamp_native_module_close(inspection);
    std::puts("Original Winamp VIS header, 576-byte data buffers, Init, Render, Config and Quit test passed.");
    return 0;
}
