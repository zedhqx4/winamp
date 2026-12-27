#include "OUT.H"
#include "native_module.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstring>

namespace {
using GetOutModule = Out_Module *(WINAMP_PLUGIN_CALL *)(void);
int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return fail("Expected the path to out_sdl3");
    if (!SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"))
        return fail("Could not select SDL dummy audio backend");

    char error[512] = {};
    winamp_native_module *module_handle = nullptr;
    if (winamp_native_module_open(argv[1], &module_handle, error, sizeof(error)) != 0)
        return fail(error);

    auto getter = reinterpret_cast<GetOutModule>(
        winamp_native_module_symbol(module_handle, "winampGetOutModule", error, sizeof(error)));
    if (!getter) { winamp_native_module_close(module_handle); return fail(error); }

    Out_Module *output = getter();
    if (!output || output->version != OUT_VER || output->id < 65536
        || !output->Init || !output->Quit || !output->Open || !output->Close
        || !output->Write || !output->CanWrite || !output->IsPlaying || !output->Pause
        || !output->SetVolume || !output->SetPan || !output->Flush
        || !output->GetOutputTime || !output->GetWrittenTime) {
        winamp_native_module_close(module_handle);
        return fail("out_sdl3 did not expose a complete Winamp Out_Module descriptor");
    }

    output->Init();
    if (output->Open(44100, 2, 16, 200, 0) < 0) {
        output->Quit();
        winamp_native_module_close(module_handle);
        return fail("SDL3 dummy output device could not be opened");
    }
    if (output->CanWrite() <= 0) {
        output->Close(); output->Quit(); winamp_native_module_close(module_handle);
        return fail("SDL3 output queue should accept PCM data");
    }

    char pcm[8192] = {};
    if (output->Write(pcm, static_cast<int>(sizeof(pcm))) != 0) {
        output->Close(); output->Quit(); winamp_native_module_close(module_handle);
        return fail("SDL3 output rejected a 16-bit stereo PCM buffer");
    }
    if (!output->IsPlaying()) {
        output->Close(); output->Quit(); winamp_native_module_close(module_handle);
        return fail("SDL3 output did not report active playback");
    }

    output->SetVolume(128);
    output->SetPan(-32);
    if (output->Pause(1) != 0 || output->Pause(0) != 1) {
        output->Close(); output->Quit(); winamp_native_module_close(module_handle);
        return fail("SDL3 output pause/resume state transitions");
    }
    output->Flush(1234);
    if (output->GetOutputTime() != 1234 || output->GetWrittenTime() != 1234) {
        output->Close(); output->Quit(); winamp_native_module_close(module_handle);
        return fail("SDL3 output clock after seek/flush");
    }

    output->Close();
    output->Quit();
    winamp_native_module_close(module_handle);
    std::puts("Native SDL3 Winamp output lifecycle passed with dummy audio.");
    return 0;
}
