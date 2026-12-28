#include "native_general_plugin.h"
#include "native_module.h"

#include <cstdio>
#include <cstring>

namespace {
using GetFixtureState = int (WINAMP_PLUGIN_CALL *)(void);
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the native general plugin fixture path");

    char loaderError[512] = {};
    winamp_native_module *inspection = nullptr;
    if (winamp_native_module_open(argv[1], &inspection, loaderError, sizeof(loaderError)) != 0)
        return fail(loaderError);
    auto state = reinterpret_cast<GetFixtureState>(
        winamp_native_module_symbol(inspection, "nativeGeneralFixtureState", loaderError, sizeof(loaderError)));
    if (!state) { winamp_native_module_close(inspection); return fail(loaderError); }

    NativeGeneralPlugin plugin;
    std::string error;
    if (!plugin.load(argv[1], &error)) {
        winamp_native_module_close(inspection);
        std::fprintf(stderr, "%s\n", error.c_str());
        return fail("Native general plugin failed to load");
    }
    if (!plugin.isActive() || plugin.version() != GPPHDR_VER
        || std::strcmp(plugin.description(), "Native general plugin fixture") != 0 || state() != 1) {
        plugin.unload(); winamp_native_module_close(inspection);
        return fail("Native general plugin descriptor/init");
    }

    plugin.configure();
    if (state() != 3) { plugin.unload(); winamp_native_module_close(inspection); return fail("General plugin Config callback"); }
    plugin.unload();
    if (plugin.isActive() || state() != 7) { winamp_native_module_close(inspection); return fail("General plugin Quit callback"); }

    winamp_native_module_close(inspection);
    std::puts("Original Winamp general plugin export, Init, Config and Quit test passed.");
    return 0;
}
