#include "IN2.H"
#include "native_plugin_host.h"

#include <sndfile.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr int kMaximumChannels = 8;
constexpr sf_count_t kFramesPerBlock = 576;
constexpr int kMaximumOutputBytes = 8192;
constexpr int kMaximumDspMultiplier = 2;

std::mutex g_state_mutex;
std::mutex g_host_mutex;
std::condition_variable g_state_changed;
std::thread g_worker;
std::atomic<bool> g_stop{false};
std::atomic<bool> g_paused{false};
std::atomic<int> g_length_ms{0};
std::atomic<int> g_volume{255};
std::atomic<int> g_pan{0};
std::atomic<int> g_pending_seek{-1};
SNDFILE *g_file = nullptr;
SF_INFO g_info = {};
std::string g_current_file;
winamp_native_host_callbacks_v1 g_host = {};

extern In_Module input_module;

void close_source_locked()
{
    if (g_file) {
        sf_close(g_file);
        g_file = nullptr;
    }
    std::memset(&g_info, 0, sizeof(g_info));
    g_current_file.clear();
    g_length_ms.store(0);
}

void notify_eof()
{
    winamp_native_host_callbacks_v1 callbacks = {};
    {
        std::lock_guard<std::mutex> lock(g_host_mutex);
        callbacks = g_host;
    }
    if (callbacks.post_input_eof)
        callbacks.post_input_eof(callbacks.context);
}

void playback_worker(SNDFILE *file, SF_INFO info)
{
    const int frame_bytes = info.channels * static_cast<int>(sizeof(short));
    const sf_count_t block_frames = std::min<sf_count_t>(
        kFramesPerBlock, kMaximumOutputBytes / (frame_bytes * kMaximumDspMultiplier));
    if (block_frames <= 0) {
        g_stop.store(true);
        return;
    }

    std::array<short, static_cast<size_t>(kFramesPerBlock) * kMaximumChannels * kMaximumDspMultiplier> samples = {};
    bool eof = false;

    while (!g_stop.load()) {
        const int requested_seek = g_pending_seek.exchange(-1);
        if (requested_seek >= 0 && info.samplerate > 0) {
            const sf_count_t frame = static_cast<sf_count_t>(requested_seek) * info.samplerate / 1000;
            if (sf_seek(file, frame, SEEK_SET) >= 0) {
                eof = false;
                if (input_module.outMod)
                    input_module.outMod->Flush(requested_seek);
            }
        }

        if (g_stop.load())
            break;

        if (g_paused.load()) {
            std::unique_lock<std::mutex> lock(g_state_mutex);
            g_state_changed.wait_for(lock, std::chrono::milliseconds(10), [] {
                return g_stop.load() || !g_paused.load() || g_pending_seek.load() >= 0;
            });
            continue;
        }

        if (eof) {
            if (input_module.outMod && !input_module.outMod->IsPlaying()) {
                notify_eof();
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        const bool dsp_active = input_module.dsp_isactive && input_module.dsp_dosamples
            && input_module.dsp_isactive();
        const int required_bytes = static_cast<int>(block_frames) * frame_bytes * (dsp_active ? 2 : 1);
        if (!input_module.outMod || input_module.outMod->CanWrite() < required_bytes) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }

        const sf_count_t frames_read = sf_readf_short(file, samples.data(), block_frames);
        if (frames_read <= 0) {
            eof = true;
            if (input_module.outMod)
                input_module.outMod->Write(nullptr, 0);
            continue;
        }

        sf_count_t output_frames = frames_read;
        if (dsp_active) {
            const int processed = input_module.dsp_dosamples(samples.data(), static_cast<int>(frames_read),
                                                             16, info.channels, info.samplerate);
            if (processed < 0 || processed > static_cast<int>(frames_read * 2)
                || processed > static_cast<int>(samples.size() / static_cast<size_t>(info.channels))
                || processed * frame_bytes > kMaximumOutputBytes) {
                eof = true;
                if (input_module.outMod)
                    input_module.outMod->Write(nullptr, 0);
                continue;
            }
            output_frames = processed;
        }

        if (output_frames == 0)
            continue;

        if (input_module.outMod) {
            const int timestamp = input_module.outMod->GetWrittenTime();
            if (output_frames >= 576) {
                if (input_module.SAAddPCMData)
                    input_module.SAAddPCMData(samples.data(), info.channels, 16, timestamp);
                if (input_module.VSAAddPCMData)
                    input_module.VSAAddPCMData(samples.data(), info.channels, 16, timestamp);
            }
            const int bytes = static_cast<int>(output_frames) * frame_bytes;
            if (input_module.outMod->Write(reinterpret_cast<char *>(samples.data()), bytes) != 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
}

int is_supported_audio_file(const char *filename)
{
    if (!filename || !*filename)
        return 0;
    const char *extension = std::strrchr(filename, '.');
    if (!extension)
        return 0;

    std::string lower(extension);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    static const char *extensions[] = {
        ".wav", ".wave", ".aiff", ".aif", ".aifc", ".au", ".snd",
        ".flac", ".ogg", ".oga", ".opus", ".caf", ".w64", ".rf64",
        ".voc", ".svx", ".ircam", ".mat", ".paf", ".htk", ".sds",
        ".avr", ".sd2", ".xi", ".mp3", nullptr
    };
    for (const char **candidate = extensions; *candidate; ++candidate) {
        if (lower == *candidate)
            return 1;
    }
    return 0;
}

int WINAMP_PLUGIN_CALL input_init()
{
    return IN_INIT_SUCCESS;
}

void WINAMP_PLUGIN_CALL input_quit()
{
    g_stop.store(true);
    g_state_changed.notify_all();
    if (g_worker.joinable())
        g_worker.join();
    if (input_module.outMod)
        input_module.outMod->Close();
    if (input_module.SAVSADeInit)
        input_module.SAVSADeInit();
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        close_source_locked();
    }
}

void input_get_file_info(const in_char *filename, in_char *title, int *length_in_ms)
{
    std::string fallback_path;
    const char *path = (filename && filename[0]) ? filename : nullptr;
    if (!path) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        fallback_path = g_current_file;
        path = fallback_path.empty() ? nullptr : fallback_path.c_str();
    }
    if (!path) {
        if (length_in_ms)
            *length_in_ms = -1;
        if (title)
            title[0] = '\0';
        return;
    }

    SF_INFO info = {};
    SNDFILE *file = sf_open(path, SFM_READ, &info);
    if (!file) {
        if (length_in_ms)
            *length_in_ms = -1;
        if (title)
            std::snprintf(title, GETFILEINFO_TITLE_LENGTH, "%s", path);
        return;
    }

    if (length_in_ms && info.samplerate > 0)
        *length_in_ms = static_cast<int>(std::min<sf_count_t>(info.frames * 1000 / info.samplerate, INT_MAX));

    if (title) {
        const char *metadata = sf_get_string(file, SF_STR_TITLE);
        if (metadata && *metadata)
            std::snprintf(title, GETFILEINFO_TITLE_LENGTH, "%s", metadata);
        else {
            const char *base = std::strrchr(path, '/');
            std::snprintf(title, GETFILEINFO_TITLE_LENGTH, "%s", base ? base + 1 : path);
        }
    }
    sf_close(file);
}

int WINAMP_PLUGIN_CALL input_is_our_file(const in_char *filename)
{
    return is_supported_audio_file(filename);
}

int WINAMP_PLUGIN_CALL input_play(const in_char *filename)
{
    if (!filename || !filename[0] || !input_module.outMod)
        return -1;

    g_stop.store(true);
    g_state_changed.notify_all();
    if (g_worker.joinable())
        g_worker.join();

    input_module.outMod->Close();
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        close_source_locked();
    }

    SF_INFO info = {};
    SNDFILE *file = sf_open(filename, SFM_READ, &info);
    if (!file)
        return -1;
    if (info.channels < 1 || info.channels > kMaximumChannels || info.samplerate < 8000 || info.samplerate > 384000) {
        sf_close(file);
        return -2;
    }

    const int length_ms = static_cast<int>(std::min<sf_count_t>(info.frames * 1000 / info.samplerate, INT_MAX));
    const int latency = input_module.outMod->Open(info.samplerate, info.channels, 16, -1, -1);
    if (latency < 0) {
        sf_close(file);
        return -2;
    }

    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_file = file;
        g_info = info;
        g_current_file = filename;
    }
    g_length_ms.store(length_ms);
    g_pending_seek.store(-1);
    g_stop.store(false);
    g_paused.store(false);

    input_module.outMod->SetVolume(g_volume.load());
    input_module.outMod->SetPan(g_pan.load());
    if (input_module.SAVSAInit)
        input_module.SAVSAInit(latency, info.samplerate);
    if (input_module.VSASetInfo)
        input_module.VSASetInfo(info.samplerate, info.channels);
    if (input_module.SetInfo) {
        const int bitrate = static_cast<int>((static_cast<int64_t>(info.samplerate) * info.channels * 16) / 1000);
        input_module.SetInfo(bitrate, info.samplerate / 1000, info.channels > 1, 1);
    }

    try {
        g_worker = std::thread(playback_worker, file, info);
    } catch (...) {
        input_module.outMod->Close();
        if (input_module.SAVSADeInit)
            input_module.SAVSADeInit();
        std::lock_guard<std::mutex> lock(g_state_mutex);
        close_source_locked();
        return -2;
    }
    return 0;
}

void WINAMP_PLUGIN_CALL input_pause()
{
    g_paused.store(true);
    if (input_module.outMod)
        input_module.outMod->Pause(1);
    g_state_changed.notify_all();
}

void WINAMP_PLUGIN_CALL input_unpause()
{
    g_paused.store(false);
    if (input_module.outMod)
        input_module.outMod->Pause(0);
    g_state_changed.notify_all();
}

int WINAMP_PLUGIN_CALL input_is_paused()
{
    return g_paused.load() ? 1 : 0;
}

void WINAMP_PLUGIN_CALL input_stop()
{
    g_stop.store(true);
    g_state_changed.notify_all();
    if (g_worker.joinable())
        g_worker.join();
    if (input_module.outMod)
        input_module.outMod->Close();
    if (input_module.SAVSADeInit)
        input_module.SAVSADeInit();
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        close_source_locked();
    }
    g_paused.store(false);
}

int WINAMP_PLUGIN_CALL input_get_length()
{
    return g_length_ms.load();
}

int WINAMP_PLUGIN_CALL input_get_output_time()
{
    return input_module.outMod ? input_module.outMod->GetOutputTime() : 0;
}

void WINAMP_PLUGIN_CALL input_set_output_time(int time_ms)
{
    g_pending_seek.store(std::max(time_ms, 0));
    g_state_changed.notify_all();
}

void WINAMP_PLUGIN_CALL input_set_volume(int volume)
{
    g_volume.store(volume == -666 ? 255 : std::clamp(volume, 0, 255));
    if (input_module.outMod)
        input_module.outMod->SetVolume(g_volume.load());
}

void WINAMP_PLUGIN_CALL input_set_pan(int pan)
{
    g_pan.store(std::clamp(pan, -128, 128));
    if (input_module.outMod)
        input_module.outMod->SetPan(g_pan.load());
}

In_Module input_module = {
    static_cast<int>(static_cast<uint32_t>(IN_VER_RET)),
    const_cast<char *>("Winamp native libsndfile input module"),
    nullptr, nullptr,
    const_cast<char *>("wav\0Waveform audio\0wave\0Waveform audio\0aiff\0Audio Interchange File Format\0aif\0Audio Interchange File Format\0aifc\0Compressed AIFF\0au\0Sun/NeXT audio\0snd\0Sun/NeXT audio\0flac\0FLAC audio\0ogg\0Ogg Vorbis audio\0oga\0Ogg audio\0opus\0Opus audio\0caf\0Core Audio Format\0w64\0Wave64 audio\0rf64\0RF64 audio\0voc\0Creative Voice audio\0svx\0Amiga IFF audio\0ircam\0IRCAM audio\0mat\0MAT audio\0paf\0PARIS audio\0htk\0HTK audio\0sds\0MIDI Sample Dump\0avr\0Audio Visual Research audio\0sd2\0Sound Designer II audio\0xi\0FastTracker XI audio\0mp3\0MPEG Layer III audio\0\0"),
    1,
    IN_MODULE_FLAG_USES_OUTPUT_PLUGIN,
    nullptr, nullptr,
    input_init,
    input_quit,
    input_get_file_info,
    nullptr,
    input_is_our_file,
    input_play,
    input_pause,
    input_unpause,
    input_is_paused,
    input_stop,
    input_get_length,
    input_get_output_time,
    input_set_output_time,
    input_set_volume,
    input_set_pan,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr
};

} // namespace

extern "C" WINAMP_PLUGIN_EXPORT In_Module *WINAMP_PLUGIN_CALL winampGetInModule2(void)
{
    return &input_module;
}

extern "C" WINAMP_PLUGIN_EXPORT int WINAMP_PLUGIN_CALL winampNativeGetMetadataV1(
    const char *filename, const char *field, char *destination, size_t capacity)
{
    if (!filename || !*filename || !field || !*field || !destination || capacity == 0)
        return -1;
    destination[0] = '\0';

    if (!std::strcmp(field, "duration")) {
        SF_INFO duration_info = {};
        SNDFILE *duration_file = sf_open(filename, SFM_READ, &duration_info);
        if (!duration_file)
            return -1;
        if (duration_info.samplerate > 0 && duration_info.frames >= 0) {
            const long long duration_ms = static_cast<long long>(duration_info.frames) * 1000LL / duration_info.samplerate;
            std::snprintf(destination, capacity, "%lld", duration_ms);
        }
        sf_close(duration_file);
        return destination[0] ? 1 : 0;
    }

    int field_id = 0;
    if (!std::strcmp(field, "title")) field_id = SF_STR_TITLE;
    else if (!std::strcmp(field, "artist")) field_id = SF_STR_ARTIST;
    else if (!std::strcmp(field, "album")) field_id = SF_STR_ALBUM;
    else if (!std::strcmp(field, "genre")) field_id = SF_STR_GENRE;
    else if (!std::strcmp(field, "date") || !std::strcmp(field, "year")) field_id = SF_STR_DATE;
    else if (!std::strcmp(field, "track") || !std::strcmp(field, "tracknumber")) field_id = SF_STR_TRACKNUMBER;
    else if (!std::strcmp(field, "comment")) field_id = SF_STR_COMMENT;
    else if (!std::strcmp(field, "copyright")) field_id = SF_STR_COPYRIGHT;
    else if (!std::strcmp(field, "software")) field_id = SF_STR_SOFTWARE;
    else if (!std::strcmp(field, "license")) field_id = SF_STR_LICENSE;
    else return 0;

    SF_INFO info = {};
    SNDFILE *file = sf_open(filename, SFM_READ, &info);
    if (!file)
        return -1;
    const char *value = sf_get_string(file, field_id);
    if (value && *value)
        std::snprintf(destination, capacity, "%s", value);
    sf_close(file);
    return destination[0] ? 1 : 0;
}

extern "C" WINAMP_PLUGIN_EXPORT int WINAMP_PLUGIN_CALL winampNativeSetHostCallbacksV1(
    const winamp_native_host_callbacks_v1 *callbacks)
{
    std::lock_guard<std::mutex> lock(g_host_mutex);
    if (!callbacks) {
        std::memset(&g_host, 0, sizeof(g_host));
        return 0;
    }
    if (callbacks->version != WINAMP_NATIVE_HOST_V1
        || callbacks->struct_size < sizeof(winamp_native_host_callbacks_v1))
        return -1;
    g_host = *callbacks;
    return 0;
}
