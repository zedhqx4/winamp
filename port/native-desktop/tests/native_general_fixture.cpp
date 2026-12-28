#include "GEN.H"

namespace {
int initialized = 0;
int configured = 0;
int quitCalled = 0;
int WINAMP_PLUGIN_CALL init() { initialized = 1; return GEN_INIT_SUCCESS; }
void WINAMP_PLUGIN_CALL config() { if (initialized) ++configured; }
void WINAMP_PLUGIN_CALL quit() { if (initialized) quitCalled = 1; initialized = 0; }
winampGeneralPurposePlugin plugin = {
    GPPHDR_VER, const_cast<char *>("Native general plugin fixture"),
    init, config, quit, nullptr, nullptr
};
}

extern "C" WINAMP_PLUGIN_EXPORT winampGeneralPurposePlugin *WINAMP_PLUGIN_CALL winampGetGeneralPurposePlugin(void)
{
    return &plugin;
}

extern "C" WINAMP_PLUGIN_EXPORT int WINAMP_PLUGIN_CALL nativeGeneralFixtureState(void)
{
    return (initialized ? 1 : 0) | (configured ? 2 : 0) | (quitCalled ? 4 : 0);
}
