#include "OUT.H"
#include "native_module.h"

#include <cstdio>

namespace {
using GetOutModule = Out_Module *(WINAMP_PLUGIN_CALL *)(void);

int fail(const char *message)
{
    std::fprintf(stderr, "FAIL: %s\n", message);
    return 1;
}
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the path to out_sdl3");

    char error[512] = {};
    winamp_native_module *module_handle = nullptr;
    if (winamp_native_module_open(argv[1], &module_handle, error, sizeof(error)) != 0)
        return fail(error);

    auto getter = reinterpret_cast<GetOutModule>(
        winamp_native_module_symbol(module_handle, "winampGetOutModule", error, sizeof(error)));
    if (!getter) {
        winamp_native_module_close(module_handle);
        return fail(error);
    }

    Out_Module *output = getter();
    const bool valid = output && output->version == OUT_VER && output->id >= 65536
        && output->Init && output->Quit && output->Open && output->Close
        && output->Write && output->CanWrite && output->IsPlaying && output->Pause
        && output->SetVolume && output->SetPan && output->Flush
        && output->GetOutputTime && output->GetWrittenTime;

    winamp_native_module_close(module_handle);
    if (!valid)
        return fail("out_sdl3 did not expose a complete Winamp Out_Module descriptor");

    std::puts("Native SDL3 Winamp output descriptor passed.");
    return 0;
}
