#include "OUT.H"
#include "pcm.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <mutex>
#include <vector>

namespace {

std::mutex g_mutex;
SDL_AudioStream *g_stream = nullptr;
bool g_audio_initialized = false;
bool g_paused = true;
int g_sample_rate = 0;
int g_channels = 0;
int g_bits_per_sample = 0;
int g_frame_bytes = 0;
int g_max_buffer_ms = 500;
int g_volume = 255;
int g_pan = 0;
uint64_t g_written_frames = 0;
std::vector<float> g_float_buffer;

void close_locked()
{
    if (g_stream) {
        SDL_DestroyAudioStream(g_stream);
        g_stream = nullptr;
    }
    g_paused = true;
    g_sample_rate = 0;
    g_channels = 0;
    g_bits_per_sample = 0;
    g_frame_bytes = 0;
    g_written_frames = 0;
    g_float_buffer.clear();
}

int queued_frames_locked()
{
    if (!g_stream || g_channels <= 0)
        return 0;
    const int queued_bytes = SDL_GetAudioStreamQueued(g_stream);
    if (queued_bytes <= 0)
        return 0;
    const int bytes_per_frame = g_channels * static_cast<int>(sizeof(float));
    return queued_bytes / bytes_per_frame;
}

int can_write_locked()
{
    if (!g_stream || g_sample_rate <= 0 || g_frame_bytes <= 0)
        return 0;
    const int64_t capacity_frames = (static_cast<int64_t>(g_sample_rate) * g_max_buffer_ms) / 1000;
    const int64_t pending_frames = queued_frames_locked();
    const int64_t free_frames = std::max<int64_t>(0, capacity_frames - pending_frames);
    const int64_t free_bytes = free_frames * g_frame_bytes;
    return static_cast<int>(std::min<int64_t>(free_bytes, std::numeric_limits<int>::max()));
}

void apply_volume_and_pan(float *samples, size_t frames)
{
    const float volume = static_cast<float>(g_volume) / 255.0f;
    const float left_gain = g_pan > 0 ? (128.0f - static_cast<float>(g_pan)) / 128.0f : 1.0f;
    const float right_gain = g_pan < 0 ? (128.0f + static_cast<float>(g_pan)) / 128.0f : 1.0f;

    if (g_channels == 1) {
        for (size_t i = 0; i < frames; ++i)
            samples[i] *= volume;
        return;
    }

    for (size_t frame = 0; frame < frames; ++frame) {
        float *sample = samples + frame * static_cast<size_t>(g_channels);
        sample[0] *= volume * left_gain;
        sample[1] *= volume * right_gain;
        for (int channel = 2; channel < g_channels; ++channel)
            sample[channel] *= volume;
    }
}

void WINAMP_PLUGIN_CALL output_init()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_audio_initialized)
        g_audio_initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
}

void WINAMP_PLUGIN_CALL output_quit()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    close_locked();
    if (g_audio_initialized) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio_initialized = false;
    }
}

int WINAMP_PLUGIN_CALL output_open(int sample_rate, int channels, int bits_per_sample, int buffer_length_ms, int)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    close_locked();

    if (sample_rate < 8000 || sample_rate > 384000 || channels < 1 || channels > 8
        || (bits_per_sample != 8 && bits_per_sample != 16 && bits_per_sample != 24 && bits_per_sample != 32))
        return -1;

    if (!g_audio_initialized) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
            return -1;
        g_audio_initialized = true;
    }

    g_sample_rate = sample_rate;
    g_channels = channels;
    g_bits_per_sample = bits_per_sample;
    g_frame_bytes = channels * (bits_per_sample / 8);
    g_max_buffer_ms = buffer_length_ms > 0 ? std::clamp(buffer_length_ms, 100, 2000) : 500;
    g_volume = 255;
    g_pan = 0;
    g_written_frames = 0;

    const SDL_AudioSpec source_spec = {SDL_AUDIO_F32, static_cast<Uint8>(channels), sample_rate};
    g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &source_spec, nullptr, nullptr);
    if (!g_stream) {
        close_locked();
        return -1;
    }

    if (!SDL_ResumeAudioStreamDevice(g_stream)) {
        close_locked();
        return -1;
    }
    g_paused = false;
    return g_max_buffer_ms;
}

void WINAMP_PLUGIN_CALL output_close()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    close_locked();
}

int WINAMP_PLUGIN_CALL output_write(char *buffer, int length)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_stream || length < 0 || g_frame_bytes <= 0)
        return -1;
    if (length == 0)
        return 0;
    if (!buffer)
        return -1;
    if ((length % g_frame_bytes) != 0)
        return -1;
    if (can_write_locked() < length)
        return 1; // Winamp will retry when the output queue has room.

    const size_t frame_count = static_cast<size_t>(length / g_frame_bytes);
    const size_t sample_count = frame_count * static_cast<size_t>(g_channels);
    try {
        g_float_buffer.resize(sample_count);
    } catch (...) {
        return 1;
    }
    if (nsutil_pcm_IntToFloat_Interleaved(g_float_buffer.data(), buffer, g_bits_per_sample, sample_count) != 0)
        return -1;

    apply_volume_and_pan(g_float_buffer.data(), frame_count);
    if (sample_count > static_cast<size_t>(std::numeric_limits<int>::max()) / sizeof(float))
        return -1;
    const int output_bytes = static_cast<int>(sample_count * sizeof(float));
    if (!SDL_PutAudioStreamData(g_stream, g_float_buffer.data(), output_bytes))
        return 1;

    g_written_frames += frame_count;
    return 0;
}

int WINAMP_PLUGIN_CALL output_can_write()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return can_write_locked();
}

int WINAMP_PLUGIN_CALL output_is_playing()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_stream)
        return 0;
    return queued_frames_locked() > 0 ? 1 : 0;
}

int WINAMP_PLUGIN_CALL output_pause(int pause)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const int previous = g_paused ? 1 : 0;
    if (!g_stream)
        return previous;

    const bool should_pause = pause != 0;
    const bool ok = should_pause ? SDL_PauseAudioStreamDevice(g_stream) : SDL_ResumeAudioStreamDevice(g_stream);
    if (ok)
        g_paused = should_pause;
    return previous;
}

void WINAMP_PLUGIN_CALL output_set_volume(int volume)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_volume = std::clamp(volume, 0, 255);
}

void WINAMP_PLUGIN_CALL output_set_pan(int pan)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pan = std::clamp(pan, -128, 128);
}

void WINAMP_PLUGIN_CALL output_flush(int time_ms)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_stream || g_sample_rate <= 0)
        return;
    SDL_ClearAudioStream(g_stream);
    const uint64_t positive_time = static_cast<uint64_t>(std::max(time_ms, 0));
    g_written_frames = (positive_time * static_cast<uint64_t>(g_sample_rate)) / 1000u;
    g_float_buffer.clear();
}

int WINAMP_PLUGIN_CALL output_time(bool written_time)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_stream || g_sample_rate <= 0)
        return 0;
    uint64_t frames = g_written_frames;
    if (!written_time) {
        const uint64_t pending = static_cast<uint64_t>(queued_frames_locked());
        frames = pending > frames ? 0 : frames - pending;
    }
    const uint64_t milliseconds = (frames * 1000u) / static_cast<uint64_t>(g_sample_rate);
    return static_cast<int>(std::min<uint64_t>(milliseconds, static_cast<uint64_t>(std::numeric_limits<int>::max())));
}

int WINAMP_PLUGIN_CALL output_get_time()
{
    return output_time(false);
}

int WINAMP_PLUGIN_CALL output_get_written_time()
{
    return output_time(true);
}

Out_Module output_module = {
    OUT_VER,
    const_cast<char *>("Winamp SDL3 native output module"),
    65536 + 3,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    output_init,
    output_quit,
    output_open,
    output_close,
    output_write,
    output_can_write,
    output_is_playing,
    output_pause,
    output_set_volume,
    output_set_pan,
    output_flush,
    output_get_time,
    output_get_written_time
};

} // namespace

extern "C" WINAMP_PLUGIN_EXPORT Out_Module *WINAMP_PLUGIN_CALL winampGetOutModule(void)
{
    return &output_module;
}
