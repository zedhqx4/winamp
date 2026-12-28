#include "IN2.H"
#include "OUT.H"
#include "native_module.h"
#include "native_plugin_host.h"

#include <sndfile.h>
#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {
using GetInModule = In_Module *(WINAMP_PLUGIN_CALL *)(void);
using GetOutModule = Out_Module *(WINAMP_PLUGIN_CALL *)(void);
using SetHostCallbacks = int (WINAMP_PLUGIN_CALL *)(const winamp_native_host_callbacks_v1 *);
using GetMetadata = int (WINAMP_PLUGIN_CALL *)(const char *, const char *, char *, size_t);
std::atomic<int> g_eof_count{0};
void on_eof(void *) { g_eof_count.fetch_add(1); }

int fail(const char *message) { std::fprintf(stderr, "FAIL: %s\n", message); return 1; }

bool create_wave(std::string &path)
{
    char temporary[] = "/tmp/winamp-native-input-XXXXXX";
    const int fd = mkstemp(temporary);
    if (fd < 0)
        return false;
    close(fd);
    path = temporary;

    SF_INFO info = {};
    info.samplerate = 44100;
    info.channels = 2;
    info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
    SNDFILE *file = sf_open(path.c_str(), SFM_WRITE, &info);
    if (!file)
        return false;

    std::vector<short> samples(4410 * 2);
    for (size_t frame = 0; frame < 4410; ++frame) {
        const short value = static_cast<short>((frame % 100) * 120);
        samples[frame * 2] = value;
        samples[frame * 2 + 1] = static_cast<short>(-value);
    }
    sf_set_string(file, SF_STR_TITLE, "Native Fixture Title");
    sf_set_string(file, SF_STR_ARTIST, "Native Fixture Artist");
    sf_set_string(file, SF_STR_ALBUM, "Native Fixture Album");
    const sf_count_t written = sf_writef_short(file, samples.data(), 4410);
    sf_close(file);
    return written == 4410;
}

}

int main(int argc, char **argv)
{
    if (argc != 3)
        return fail("Expected in_sndfile and out_sdl3 module paths");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

    std::string wave_path;
    if (!create_wave(wave_path))
        return fail("Could not create WAV fixture");

    char error[512] = {};
    winamp_native_module *output_handle = nullptr;
    winamp_native_module *input_handle = nullptr;
    if (winamp_native_module_open(argv[2], &output_handle, error, sizeof(error)) != 0)
        return fail(error);
    if (winamp_native_module_open(argv[1], &input_handle, error, sizeof(error)) != 0) {
        winamp_native_module_close(output_handle);
        return fail(error);
    }

    auto get_output = reinterpret_cast<GetOutModule>(
        winamp_native_module_symbol(output_handle, "winampGetOutModule", error, sizeof(error)));
    auto get_input = reinterpret_cast<GetInModule>(
        winamp_native_module_symbol(input_handle, "winampGetInModule2", error, sizeof(error)));
    auto set_callbacks = reinterpret_cast<SetHostCallbacks>(
        winamp_native_module_symbol(input_handle, "winampNativeSetHostCallbacksV1", error, sizeof(error)));
    auto get_metadata = reinterpret_cast<GetMetadata>(
        winamp_native_module_symbol(input_handle, "winampNativeGetMetadataV1", error, sizeof(error)));
    if (!get_output || !get_input || !set_callbacks || !get_metadata) {
        winamp_native_module_close(input_handle);
        winamp_native_module_close(output_handle);
        return fail(error[0] ? error : "Missing native input/output exports");
    }

    const winamp_native_host_callbacks_v1 callbacks = {sizeof(callbacks), WINAMP_NATIVE_HOST_V1, on_eof, nullptr};
    if (set_callbacks(&callbacks) != 0) {
        winamp_native_module_close(input_handle);
        winamp_native_module_close(output_handle);
        return fail("Could not install native host callbacks");
    }

    Out_Module *output = get_output();
    In_Module *input = get_input();
    if (!output || !input || output->version != OUT_VER || input->version != static_cast<int>(static_cast<uint32_t>(IN_VER_RET))
        || input->IsOurFile(wave_path.c_str()) == 0) {
        winamp_native_module_close(input_handle);
        winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("Native input or output descriptor invalid");
    }

    output->Init();
    if (input->Init() != IN_INIT_SUCCESS) {
        output->Quit();
        winamp_native_module_close(input_handle);
        winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("libsndfile input Init failed");
    }
    input->outMod = output;
    input->SetInfo = [](int, int, int, int) {};
    input->SAVSAInit = [](int, int) {};
    input->SAVSADeInit = []() {};
    input->VSASetInfo = [](int, int) {};

    char title[GETFILEINFO_TITLE_LENGTH] = {};
    int length_ms = 0;
    char metadata[128] = {};
    if (get_metadata(wave_path.c_str(), "title", metadata, sizeof(metadata)) != 1
        || std::strcmp(metadata, "Native Fixture Title") != 0) {
        input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("native metadata title");
    }
    if (get_metadata(wave_path.c_str(), "artist", metadata, sizeof(metadata)) != 1
        || std::strcmp(metadata, "Native Fixture Artist") != 0) {
        input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("native metadata artist");
    }
    if (get_metadata(wave_path.c_str(), "unsupported-field", metadata, sizeof(metadata)) != 0) {
        input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("native metadata rejects unknown field");
    }

    input->GetFileInfo(wave_path.c_str(), title, &length_ms);
    if (length_ms != 100 || title[0] == '\0') {
        input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("libsndfile metadata and duration");
    }

    if (input->Play(wave_path.c_str()) != 0) {
        input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("Native WAV playback could not start");
    }
    if (input->GetLength() != 100) {
        input->Stop(); input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("Input duration callback after Play");
    }
    input->Pause();
    if (!input->IsPaused()) {
        input->Stop(); input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("Input pause state");
    }
    input->SetOutputTime(50);
    input->UnPause();
    if (input->IsPaused()) {
        input->Stop(); input->Quit(); output->Quit();
        winamp_native_module_close(input_handle); winamp_native_module_close(output_handle);
        unlink(wave_path.c_str());
        return fail("Input resume state");
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (g_eof_count.load() == 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const bool reached_eof = g_eof_count.load() > 0;

    const int final_output_time = input->GetOutputTime();
    input->Stop();
    input->Quit();
    output->Quit();
    winamp_native_module_close(input_handle);
    winamp_native_module_close(output_handle);
    unlink(wave_path.c_str());

    if (!reached_eof)
        return fail("Input plugin did not report EOF after output drained");
    if (final_output_time < 50 || final_output_time > 1000)
        return fail("Input seek and output clock callbacks");
    std::puts("Native libsndfile -> Winamp Out_Module -> SDL3 playback test passed.");
    return 0;
}
