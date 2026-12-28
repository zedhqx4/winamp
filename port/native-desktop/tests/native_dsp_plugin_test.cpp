#include "native_dsp_plugin.h"

#include <cstdio>
#include <vector>

namespace {
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the native DSP fixture module path");

    std::string error;
    std::vector<NativeDspPlugin::ModuleInfo> modules;
    if (!NativeDspPlugin::enumerate(argv[1], &modules, &error) || modules.size() != 1
        || modules[0].index != 0 || modules[0].description != "Native DSP test module")
        return fail("Native DSP module enumeration");

    NativeDspPlugin dsp;
    if (!dsp.load(argv[1], 0, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return fail("Native DSP fixture failed to load");
    }
    if (!dsp.isActive() || std::string(dsp.description()) != "Native DSP test module")
        return fail("Native DSP module state and description");

    short samples[] = {1000, -1000, 2000, -2000, 3000, -3000, 4000, -4000};
    const int processed = dsp.process(samples, 4, 16, 2, 44100);
    const short expected[] = {500, -500, 1000, -1000, 1500, -1500, 2000, -2000};
    if (processed != 4)
        return fail("DSP ModifySamples frame count");
    for (int i = 0; i < 8; ++i)
        if (samples[i] != expected[i])
            return fail("DSP ModifySamples interleaved PCM data");

    dsp.unload();
    if (dsp.isActive())
        return fail("Native DSP module unload");
    std::puts("Original Winamp native DSP header, module index, Init, ModifySamples and Quit test passed.");
    return 0;
}
