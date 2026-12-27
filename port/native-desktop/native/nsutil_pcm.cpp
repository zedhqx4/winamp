#include "pcm.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace {

template <typename T>
T clip_truncate(double value, double minimum, double maximum)
{
    if (std::isnan(value))
        value = 0.0;
    if (value <= minimum)
        return static_cast<T>(minimum);
    if (value >= maximum)
        return static_cast<T>(maximum);
    return static_cast<T>(std::trunc(value));
}

int validate_buffers(const void *output, const void *input, size_t count)
{
    return count == 0 || (output && input) ? 0 : -1;
}

int32_t read_s24_left_justified(const uint8_t *source)
{
    const uint32_t bits = (static_cast<uint32_t>(source[0]) << 8)
                        | (static_cast<uint32_t>(source[1]) << 16)
                        | (static_cast<uint32_t>(source[2]) << 24);
    int32_t sample;
    std::memcpy(&sample, &bits, sizeof(sample));
    return sample;
}

void write_s24_left_justified(uint8_t *destination, int32_t sample)
{
    const uint32_t bits = static_cast<uint32_t>(sample);
    destination[0] = static_cast<uint8_t>((bits >> 8) & 0xffu);
    destination[1] = static_cast<uint8_t>((bits >> 16) & 0xffu);
    destination[2] = static_cast<uint8_t>((bits >> 24) & 0xffu);
}

template <typename T>
T load_sample(const uint8_t *source)
{
    T sample;
    std::memcpy(&sample, source, sizeof(sample));
    return sample;
}

} // namespace

extern "C" {

int nsutil_pcm_FloatToInt_Interleaved_Gain(void *pcm, const float *input, int bps, size_t num_samples, float gain)
{
    if (validate_buffers(pcm, input, num_samples) != 0)
        return -1;

    auto *destination = static_cast<uint8_t *>(pcm);
    const double volume = static_cast<double>(gain);

    switch (bps) {
    case 8:
        for (size_t i = 0; i < num_samples; ++i) {
            const double scaled = static_cast<double>(input[i]) * volume * 128.0;
            const int centered = clip_truncate<int>(scaled, -128.0, 127.0);
            destination[i] = static_cast<uint8_t>(centered + 128);
        }
        return 0;
    case 16:
        for (size_t i = 0; i < num_samples; ++i) {
            const double scaled = static_cast<double>(input[i]) * volume * 32768.0;
            const int16_t sample = clip_truncate<int16_t>(scaled, -32768.0, 32767.0);
            std::memcpy(destination + i * sizeof(sample), &sample, sizeof(sample));
        }
        return 0;
    case 24:
        for (size_t i = 0; i < num_samples; ++i) {
            const double scaled = static_cast<double>(input[i]) * volume * 2147483648.0;
            const int32_t sample = clip_truncate<int32_t>(scaled, -2147483648.0, 2147483647.0);
            write_s24_left_justified(destination + i * 3, sample);
        }
        return 0;
    case 32:
        for (size_t i = 0; i < num_samples; ++i) {
            const double scaled = static_cast<double>(input[i]) * volume * 2147483648.0;
            const int32_t sample = clip_truncate<int32_t>(scaled, -2147483648.0, 2147483647.0);
            std::memcpy(destination + i * sizeof(sample), &sample, sizeof(sample));
        }
        return 0;
    default:
        return 0;
    }
}

int nsutil_pcm_FloatToInt_Interleaved(void *pcm, const float *input, int bps, size_t num_samples)
{
    return nsutil_pcm_FloatToInt_Interleaved_Gain(pcm, input, bps, num_samples, 1.0f);
}

int nsutil_pcm_IntToFloat_Interleaved(float *output, const void *pcm, int bps, size_t num_samples)
{
    if (validate_buffers(output, pcm, num_samples) != 0)
        return -1;

    const auto *source = static_cast<const uint8_t *>(pcm);
    switch (bps) {
    case 8:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(static_cast<int>(source[i]) - 128) * (1.0f / 256.0f);
        return 0;
    case 16:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(load_sample<int16_t>(source + i * sizeof(int16_t))) * (1.0f / 32768.0f);
        return 0;
    case 24:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(read_s24_left_justified(source + i * 3)) * (1.0f / 2147483648.0f);
        return 0;
    case 32:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(load_sample<int32_t>(source + i * sizeof(int32_t))) * (1.0f / 2147483648.0f);
        return 0;
    default:
        return 0;
    }
}

int nsutil_pcm_IntToFloat_Interleaved_Gain(float *output, const void *pcm, int bps, size_t num_samples, float gain)
{
    if (validate_buffers(output, pcm, num_samples) != 0)
        return -1;

    const auto *source = static_cast<const uint8_t *>(pcm);
    switch (bps) {
    case 8:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(static_cast<int>(source[i]) - 128) * (gain / 256.0f);
        return 0;
    case 16:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(load_sample<int16_t>(source + i * sizeof(int16_t))) * (gain / 32768.0f);
        return 0;
    case 24:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(read_s24_left_justified(source + i * 3)) * (gain / 2147483648.0f);
        return 0;
    case 32:
        for (size_t i = 0; i < num_samples; ++i)
            output[i] = static_cast<float>(load_sample<int32_t>(source + i * sizeof(int32_t))) * (gain / 2147483648.0f);
        return 0;
    default:
        return 0;
    }
}

int nsutil_pcm_S8ToS16_Interleaved(int16_t *output, const int8_t *pcm, size_t num_samples)
{
    if (num_samples == 0)
        return 0;
    if (!output || !pcm)
        return -1;

    for (size_t i = 0; i < num_samples; ++i)
        output[i] = static_cast<int16_t>(static_cast<int16_t>(pcm[i]) * 256);
    return 0;
}

int nsutil_pcm_U8ToS16_Interleaved(int16_t *output, const uint8_t *pcm, size_t num_samples)
{
    if (num_samples == 0)
        return 0;
    if (!output || !pcm)
        return -1;

    for (size_t i = 0; i < num_samples; ++i)
        output[i] = static_cast<int16_t>((static_cast<int>(pcm[i]) - 128) * 256);
    return 0;
}

} // extern "C"
