#include "DSP.H"

#include <cstddef>

namespace {
int initialized = 0;
int modified = 0;
int quitCalled = 0;

void WINAMP_PLUGIN_CALL configure(winampDSPModule *) {}
int WINAMP_PLUGIN_CALL init(winampDSPModule *) { initialized = 1; return 0; }
int WINAMP_PLUGIN_CALL modify(winampDSPModule *, short int *samples, int frames, int bits, int channels, int)
{
    if (!initialized || !samples || bits != 16 || channels < 1)
        return -1;
    for (int frame = 0; frame < frames; ++frame)
        for (int channel = 0; channel < channels; ++channel)
            samples[static_cast<size_t>(frame) * static_cast<size_t>(channels) + static_cast<size_t>(channel)] /= 2;
    modified += 1;
    return frames;
}
void WINAMP_PLUGIN_CALL quit(winampDSPModule *) { initialized = 0; quitCalled = 1; }
winampDSPModule module = {
    const_cast<char *>("Native DSP test module"), nullptr, nullptr,
    configure, init, modify, quit, nullptr
};
winampDSPModule *WINAMP_PLUGIN_CALL get_module(int index)
{
    return index == 0 ? &module : nullptr;
}
winampDSPHeader header = {DSP_HDRVER, const_cast<char *>("Native DSP fixture"), get_module, nullptr};
}

extern "C" WINAMP_PLUGIN_EXPORT winampDSPHeader *WINAMP_PLUGIN_CALL winampDSPGetHeader2(HWND)
{
    return &header;
}

extern "C" WINAMP_PLUGIN_EXPORT int WINAMP_PLUGIN_CALL nativeDspFixtureState()
{
    return (initialized ? 1 : 0) | (modified ? 2 : 0) | (quitCalled ? 4 : 0);
}
