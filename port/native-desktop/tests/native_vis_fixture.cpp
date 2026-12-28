#include "VIS.H"

namespace {
int initialized = 0;
int rendered = 0;
int configured = 0;
int quitCalled = 0;
int receivedData = 0;

void WINAMP_PLUGIN_CALL configure(winampVisModule *) { if (initialized) ++configured; }
int WINAMP_PLUGIN_CALL init(winampVisModule *module)
{
    module->spectrumNch = 2;
    module->waveformNch = 2;
    module->delayMs = 1;
    initialized = 1;
    return 0;
}
int WINAMP_PLUGIN_CALL render(winampVisModule *module)
{
    if (!initialized || !module)
        return 1;
    for (int i = 0; i < 576; ++i)
        if (module->spectrumData[0][i] || module->spectrumData[1][i]
            || module->waveformData[0][i] || module->waveformData[1][i]) {
            receivedData = 1;
            break;
        }
    ++rendered;
    return 0;
}
void WINAMP_PLUGIN_CALL quit(winampVisModule *) { if (initialized) quitCalled = 1; initialized = 0; }
winampVisModule module = {
    const_cast<char *>("Native visualization fixture"), nullptr, nullptr, 44100, 2, 0, 1,
    2, 2, {}, {}, configure, init, render, quit, nullptr
};
winampVisModule *WINAMP_PLUGIN_CALL getModule(int index) { return index == 0 ? &module : nullptr; }
winampVisHeader header = {0x102, const_cast<char *>("Native visualization fixture library"), getModule};
}

extern "C" WINAMP_PLUGIN_EXPORT winampVisHeader *WINAMP_PLUGIN_CALL winampVisGetHeader(HWND)
{
    return &header;
}

extern "C" WINAMP_PLUGIN_EXPORT int WINAMP_PLUGIN_CALL nativeVisFixtureState(void)
{
    return (initialized ? 1 : 0) | (configured ? 2 : 0) | (quitCalled ? 4 : 0) | (receivedData ? 8 : 0) | (rendered ? 16 : 0);
}
