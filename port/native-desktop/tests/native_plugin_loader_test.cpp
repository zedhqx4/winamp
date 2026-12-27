#include "native_module.h"
#include "OUT.H"

#include <cstdio>
#include <cstring>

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
        return fail("Expected the path to the test output module");

    char error[512] = {};
    winamp_native_module *native_module = nullptr;
    if (winamp_native_module_open("/path/that/does/not/exist/winamp-test.so", &native_module, error, sizeof(error)) == 0
        || native_module != nullptr || error[0] == '\\0')
        return fail("Native module loader must report a missing library");

    if (winamp_native_module_open(argv[1], &native_module, error, sizeof(error)) != 0)
        return fail(error);

    if (winamp_native_module_symbol(native_module, "winampMissingTestSymbol", error, sizeof(error)) != nullptr
        || error[0] == '\\0') {
        winamp_native_module_close(native_module);
        return fail("Native module loader must report a missing symbol");
    }
    auto get_output_module = reinterpret_cast<GetOutModule>(
        winamp_native_module_symbol(native_module, "winampGetOutModule", error, sizeof(error)));
    if (!get_output_module) {
        winamp_native_module_close(native_module);
        return fail(error);
    }

    Out_Module *output = get_output_module();
    if (!output || output->version != OUT_VER || !output->Init || !output->Quit
        || !output->Open || !output->Close || !output->Write || !output->CanWrite
        || !output->IsPlaying || !output->Pause || !output->Flush
        || !output->GetOutputTime || !output->GetWrittenTime) {
        winamp_native_module_close(native_module);
        return fail("Invalid Winamp Out_Module descriptor");
    }

    output->Init();
    if (output->Open(48000, 2, 16, 0, 0) != 33) {
        winamp_native_module_close(native_module);
        return fail("Output plugin Open callback");
    }

    char samples[4] = {0, 1, 2, 3};
    if (output->Write(samples, sizeof(samples)) != 0 || output->CanWrite() != 8188
        || output->IsPlaying() == 0 || output->GetOutputTime() != 234 || output->GetWrittenTime() != 267) {
        output->Close();
        output->Quit();
        winamp_native_module_close(native_module);
        return fail("Output plugin playback callbacks");
    }

    if (output->Pause(1) != 0 || output->Pause(0) != 1) {
        output->Close();
        output->Quit();
        winamp_native_module_close(native_module);
        return fail("Output plugin pause callback");
    }

    output->Flush(1234);
    if (output->CanWrite() != 8192) {
        output->Close();
        output->Quit();
        winamp_native_module_close(native_module);
        return fail("Output plugin flush callback");
    }

    output->Close();
    output->Quit();
    winamp_native_module_close(native_module);
    std::puts("Native Winamp output plugin ABI test passed.");
    return 0;
}
