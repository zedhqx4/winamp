#include "native_general_plugin.h"

#include <cstdio>
#include <cstring>

namespace {
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the native general plugin fixture path");
    NativeGeneralPlugin plugin;
    std::string error;
    if (!plugin.load(argv[1], &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return fail("Native general plugin failed to load");
    }
    if (!plugin.isActive() || plugin.version() != GPPHDR_VER
        || std::strcmp(plugin.description(), "Native general plugin fixture") != 0)
        return fail("Native general plugin descriptor");
    plugin.configure();
    plugin.unload();
    if (plugin.isActive())
        return fail("Native general plugin unload");
    std::puts("Original Winamp general plugin export, Init, Config and Quit test passed.");
    return 0;
}
