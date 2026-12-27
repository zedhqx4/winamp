#include "native_module.h"
#include "IN2.H"

#include <cstdio>
#include <cstring>

namespace {
using GetInModule = In_Module *(WINAMP_PLUGIN_CALL *)(void);
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the path to the test input module");

    char error[512] = {};
    winamp_native_module *native_module = nullptr;
    if (winamp_native_module_open(argv[1], &native_module, error, sizeof(error)) != 0)
        return fail(error);

    auto getter = reinterpret_cast<GetInModule>(
        winamp_native_module_symbol(native_module, "winampGetInModule2", error, sizeof(error)));
    if (!getter) { winamp_native_module_close(native_module); return fail(error); }

    In_Module *input = getter();
    if (!input || input->version != IN_VER || !input->Init || !input->Quit
        || !input->Play || !input->Pause || !input->UnPause || !input->IsPaused
        || !input->Stop || !input->GetLength || !input->GetOutputTime
        || !input->SetOutputTime || !input->SetVolume || !input->SetPan
        || !input->GetFileInfo || !input->IsOurFile) {
        winamp_native_module_close(native_module);
        return fail("Invalid Winamp In_Module descriptor");
    }

    if (input->Init() != IN_INIT_SUCCESS) { winamp_native_module_close(native_module); return fail("Input Init callback"); }
    if (!input->IsOurFile("track.fixture") || input->IsOurFile("track.mp3")) {
        input->Quit(); winamp_native_module_close(native_module); return fail("Input file recognition callback");
    }
    if (input->Play("track.fixture") != 0 || input->GetLength() != 12345 || input->IsPaused() != 0) {
        input->Quit(); winamp_native_module_close(native_module); return fail("Input playback callbacks");
    }

    input->Pause();
    if (input->IsPaused() != 1) { input->Stop(); input->Quit(); winamp_native_module_close(native_module); return fail("Input pause callback"); }
    input->UnPause();
    if (input->IsPaused() != 0) { input->Stop(); input->Quit(); winamp_native_module_close(native_module); return fail("Input unpause callback"); }
    input->SetOutputTime(6789);
    if (input->GetOutputTime() != 6789) { input->Stop(); input->Quit(); winamp_native_module_close(native_module); return fail("Input seek callback"); }
    input->SetVolume(180);
    input->SetPan(-12);

    char title[64] = {};
    int length = 0;
    input->GetFileInfo("track.fixture", title, &length);
    if (std::strcmp(title, "Native test track") != 0 || length != 12345) {
        input->Stop(); input->Quit(); winamp_native_module_close(native_module); return fail("Input metadata callback");
    }

    input->Stop();
    if (input->IsPaused() != 0) { input->Quit(); winamp_native_module_close(native_module); return fail("Input stop callback"); }
    input->Quit();
    winamp_native_module_close(native_module);
    std::puts("Native Winamp input plugin ABI test passed.");
    return 0;
}
