#include "gain_analysis.h"
#include "iir.h"
#include "fft.h"
#include "pcm.h"
#include "window.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static int fail(const char *message)
{
    fprintf(stderr, "FAIL: %s\n", message);
    return 1;
}

static int test_real_fft_perm_layout(void)
{
    nsutil_fft_t fft = NULL;
    if (nsutil_fft_Create_F32R(&fft, 3, nsutil_fft_accurate) != 0 || !fft)
        return fail("create 8-point real FFT");

    float impulse[8] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    if (nsutil_fft_Forward_F32R_IP(fft, impulse) != 0)
        return fail("forward FFT impulse");
    const float expected_impulse[] = {1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f};
    for (int i = 0; i < 8; ++i) {
        if (fabsf(impulse[i] - expected_impulse[i]) > 1.0e-5f)
            return fail("IPP Perm impulse layout");
    }

    float constant[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    if (nsutil_fft_Forward_F32R_IP(fft, constant) != 0
        || fabsf(constant[0] - 8.0f) > 1.0e-5f
        || fabsf(constant[1]) > 1.0e-5f)
        return fail("FFT DC and Nyquist bins");

    const double pi = 3.14159265358979323846;
    float cosine[8];
    for (int i = 0; i < 8; ++i)
        cosine[i] = (float)cos(2.0 * pi * 2.0 * i / 8.0);
    if (nsutil_fft_Forward_F32R_IP(fft, cosine) != 0
        || fabsf(cosine[4] - 4.0f) > 1.0e-4f
        || fabsf(cosine[5]) > 1.0e-4f)
        return fail("FFT cosine bin in Perm layout");

    float sine[8];
    for (int i = 0; i < 8; ++i)
        sine[i] = (float)sin(2.0 * pi * i / 8.0);
    if (nsutil_fft_Forward_F32R_IP(fft, sine) != 0
        || fabsf(sine[2]) > 1.0e-4f
        || fabsf(sine[3] + 4.0f) > 1.0e-4f)
        return fail("FFT forward sine imaginary sign");

    if (nsutil_fft_Forward_F32R_IP(fft, NULL) == 0)
        return fail("FFT rejects null input");
    if (nsutil_fft_Destroy_F32R(&fft) != 0 || fft != NULL)
        return fail("destroy FFT and clear handle");
    if (nsutil_fft_Destroy_F32R(&fft) != 0)
        return fail("FFT destroy is safe for empty handle");
    if (nsutil_fft_Create_F32R(&fft, 0, nsutil_fft_fast) == 0 || fft != NULL)
        return fail("FFT rejects invalid order");
    if (nsutil_fft_Create_F32R(&fft, 3, 99) == 0 || fft != NULL)
        return fail("FFT rejects invalid accuracy hint");
    return 0;
}

static int test_windows(void)
{
    float hann[8] = {0};
    const float expected_hann[] = {0.0f, 0.18825510f, 0.61126047f, 0.95048443f, 0.95048443f, 0.61126047f, 0.18825510f, 0.0f};
    if (nsutil_window_FillHann_F32_IP(hann, 8) != 0)
        return fail("fill Hann window");
    for (int i = 0; i < 8; ++i) {
        if (fabsf(hann[i] - expected_hann[i]) > 1.0e-6f)
            return fail("Hann window coefficient");
    }

    float kaiser[8] = {0};
    if (nsutil_window_FillKaiser_F32_IP(kaiser, 1.0f, 8) != 0)
        return fail("fill Kaiser window");
    if (fabsf(kaiser[0] - 0.135534f) > 1.0e-5f
        || fabsf(kaiser[1] - 0.429046f) > 1.0e-5f
        || fabsf(kaiser[2] - 0.755146f) > 1.0e-5f
        || fabsf(kaiser[3] - 0.970290f) > 1.0e-5f)
        return fail("Kaiser window coefficients");

    float signal[8];
    for (int i = 0; i < 8; ++i)
        signal[i] = 1.0f;
    if (nsutil_window_Multiply_F32_IP(signal, hann, 8) != 0
        || fabsf(signal[3] - hann[3]) > 1.0e-7f)
        return fail("window multiply");
    if (nsutil_window_Hann_F32_IP(signal, 2) == 0)
        return fail("Hann rejects too-short vector");
    if (nsutil_window_FillKaiser_F32_IP(kaiser, -1.0f, 8) == 0)
        return fail("Kaiser rejects negative alpha");
    return 0;
}

static int test_pcm_conversions(void)
{
    const float input[] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
    uint8_t pcm8[5] = {0};
    const uint8_t expected8[] = {0, 64, 128, 192, 255};
    int16_t pcm16[5] = {0};
    const int16_t expected16[] = {-32768, -16384, 0, 16384, 32767};
    uint8_t pcm24[15] = {0};
    const uint8_t expected24[] = {0x00,0x00,0x80, 0x00,0x00,0xc0, 0x00,0x00,0x00, 0x00,0x00,0x40, 0xff,0xff,0x7f};
    int32_t pcm32[5] = {0};
    const int32_t expected32[] = {INT32_MIN, -1073741824, 0, 1073741824, INT32_MAX};

    if (nsutil_pcm_FloatToInt_Interleaved(pcm8, input, 8, 5) != 0 || memcmp(pcm8, expected8, sizeof(expected8)) != 0)
        return fail("float to unsigned 8-bit PCM");
    if (nsutil_pcm_FloatToInt_Interleaved(pcm16, input, 16, 5) != 0 || memcmp(pcm16, expected16, sizeof(expected16)) != 0)
        return fail("float to signed 16-bit PCM");
    if (nsutil_pcm_FloatToInt_Interleaved(pcm24, input, 24, 5) != 0 || memcmp(pcm24, expected24, sizeof(expected24)) != 0)
        return fail("float to packed 24-bit PCM");
    if (nsutil_pcm_FloatToInt_Interleaved(pcm32, input, 32, 5) != 0 || memcmp(pcm32, expected32, sizeof(expected32)) != 0)
        return fail("float to signed 32-bit PCM");

    const float small_samples[] = {-0.001f, 0.0f, 0.001f};
    uint8_t small_pcm[3] = {0};
    const uint8_t small_expected[] = {128, 128, 128};
    if (nsutil_pcm_FloatToInt_Interleaved(small_pcm, small_samples, 8, 3) != 0
        || memcmp(small_pcm, small_expected, sizeof(small_expected)) != 0)
        return fail("unsigned 8-bit conversion truncates before adding the midpoint");

    float round_trip[5] = {0};
    if (nsutil_pcm_IntToFloat_Interleaved(round_trip, pcm24, 24, 5) != 0)
        return fail("packed 24-bit PCM to float");
    if (fabsf(round_trip[0] + 1.0f) > 1.0e-7f || fabsf(round_trip[1] + 0.5f) > 1.0e-7f
        || fabsf(round_trip[2]) > 1.0e-7f || fabsf(round_trip[3] - 0.5f) > 1.0e-7f || round_trip[4] < 0.999999f)
        return fail("signed 24-bit sign extension and normalization");

    const int8_t signed8[] = {-128, -1, 0, 127};
    const int16_t expectedSigned8[] = {-32768, -256, 0, 32512};
    int16_t expanded[4] = {0};
    if (nsutil_pcm_S8ToS16_Interleaved(expanded, signed8, 4) != 0 || memcmp(expanded, expectedSigned8, sizeof(expectedSigned8)) != 0)
        return fail("signed 8-bit to 16-bit expansion");

    const uint8_t unsigned8[] = {0, 127, 128, 255};
    const int16_t expectedUnsigned8[] = {-32768, -256, 0, 32512};
    if (nsutil_pcm_U8ToS16_Interleaved(expanded, unsigned8, 4) != 0 || memcmp(expanded, expectedUnsigned8, sizeof(expectedUnsigned8)) != 0)
        return fail("unsigned 8-bit to 16-bit expansion");
    if (nsutil_pcm_FloatToInt_Interleaved_Gain(pcm16, input, 16, 5, 2.0f) != 0 || pcm16[0] != INT16_MIN || pcm16[4] != INT16_MAX)
        return fail("PCM gain saturation");
    if (nsutil_pcm_FloatToInt_Interleaved(NULL, input, 16, 1) == 0)
        return fail("PCM rejects null destination");
    return 0;
}

static int test_iir_filter(void)
{
    const float taps[] = {0.5f, 0.5f, 1.0f, 0.0f};
    const float input[] = {1.0f, 0.0f, 0.0f, 0.0f};
    const float expected[] = {0.5f, 0.5f, 0.0f, 0.0f};
    float output[4] = {0};
    nsutil_iir_t filter = NULL;

    if (nsutil_iir_Create_F32(taps, 1, &filter) != 0 || !filter)
        return fail("IIR state creation");
    if (nsutil_iir_Filter_F32(filter, input, output, 4) != 0)
        return fail("IIR out-of-place filtering");
    for (int i = 0; i < 4; ++i) {
        if (fabsf(output[i] - expected[i]) > 1.0e-6f)
            return fail("IIR impulse response");
    }

    if (nsutil_iir_Reset_F32(filter) != 0)
        return fail("IIR state reset");
    float in_place[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    if (nsutil_iir_Filter_F32_IP(filter, in_place, 4) != 0)
        return fail("IIR in-place filtering");
    for (int i = 0; i < 4; ++i) {
        if (fabsf(in_place[i] - expected[i]) > 1.0e-6f)
            return fail("IIR in-place impulse response");
    }

    nsutil_iir_Destroy_F32(filter);
    return 0;
}

static int test_iir_filter_f64(void)
{
    const double taps[] = {1.0, 0.0, 1.0, 0.0};
    const double input[] = {0.125, -0.25, 0.5, -1.0};
    double output[4] = {0};
    nsutil_iir_t filter = NULL;

    if (nsutil_iir_Create_F64(taps, 1, &filter) != 0 || !filter)
        return fail("F64 IIR state creation");
    if (nsutil_iir_Filter_F64(filter, input, output, 4) != 0)
        return fail("F64 IIR out-of-place filtering");
    for (int i = 0; i < 4; ++i) {
        if (fabs(output[i] - input[i]) > 1.0e-12)
            return fail("F64 IIR identity response");
    }
    if (nsutil_iir_Reset_F64(filter) != 0)
        return fail("F64 IIR state reset");
    if (nsutil_iir_Destroy_F64(filter) != 0)
        return fail("F64 IIR state destruction");
    return 0;
}

static int test_replaygain_invalid_contexts(void)
{
    float sample = 0.0f;
    if (WAInitGainAnalysis(NULL, 44100) != INIT_GAIN_ANALYSIS_ERROR)
        return fail("ReplayGain rejects null initialization context");
    if (WAResetSampleFrequency(NULL, 44100) != INIT_GAIN_ANALYSIS_ERROR)
        return fail("ReplayGain rejects null reset context");
    if (WAAnalyzeSamples(NULL, &sample, NULL, 1, 1) != GAIN_ANALYSIS_ERROR)
        return fail("ReplayGain rejects null analysis context");
    if (WAGetTitleGain(NULL) != GAIN_NOT_ENOUGH_SAMPLES
        || WAGetAlbumGain(NULL) != GAIN_NOT_ENOUGH_SAMPLES)
        return fail("ReplayGain null gain query sentinel");
    if (WAAnalyzeSamples(NULL, NULL, NULL, 0, 0) != GAIN_ANALYSIS_ERROR)
        return fail("ReplayGain rejects null context even for empty block");
    WAFreeRGContext(NULL);
    return 0;
}

static int test_replaygain(void)
{
    enum { SAMPLE_RATE = 44100, SAMPLE_COUNT = 44100, CHUNK_SIZE = 4096 };
    const double pi = 3.14159265358979323846;
    float *left = (float *)malloc(sizeof(float) * SAMPLE_COUNT);
    float *right = (float *)malloc(sizeof(float) * SAMPLE_COUNT);
    void *context = WACreateRGContext();
    if (!left || !right || !context)
        return fail("ReplayGain test allocation");

    for (int i = 0; i < SAMPLE_COUNT; ++i) {
        const double phase = 2.0 * pi * 997.0 * (double)i / (double)SAMPLE_RATE;
        left[i] = (float)(0.25 * sin(phase));
        right[i] = (float)(0.20 * sin(phase * 0.73));
    }

    if (WAInitGainAnalysis(context, SAMPLE_RATE) != INIT_GAIN_ANALYSIS_OK)
        return fail("ReplayGain initialization at 44.1 kHz");

    for (int offset = 0; offset < SAMPLE_COUNT; offset += CHUNK_SIZE) {
        int count = SAMPLE_COUNT - offset;
        if (count > CHUNK_SIZE)
            count = CHUNK_SIZE;
        if (WAAnalyzeSamples(context, left + offset, right + offset, (size_t)count, 2) != GAIN_ANALYSIS_OK)
            return fail("ReplayGain streaming analysis");
    }

    const float title_gain = WAGetTitleGain(context);
    const float album_gain = WAGetAlbumGain(context);
    if (!isfinite(title_gain) || title_gain == GAIN_NOT_ENOUGH_SAMPLES)
        return fail("ReplayGain title gain result");
    if (!isfinite(album_gain) || album_gain == GAIN_NOT_ENOUGH_SAMPLES)
        return fail("ReplayGain album gain result");

    WAFreeRGContext(context);
    free(left);
    free(right);

    context = WACreateRGContext();
    if (!context)
        return fail("ReplayGain invalid-rate context allocation");
    if (WAInitGainAnalysis(context, 12345) != INIT_GAIN_ANALYSIS_ERROR)
        return fail("ReplayGain rejects unsupported sample rate");
    WAFreeRGContext(context);
    return 0;
}

int main(void)
{
    if (test_real_fft_perm_layout() != 0)
        return 1;
    if (test_windows() != 0)
        return 1;
    if (test_pcm_conversions() != 0)
        return 1;
    if (test_iir_filter() != 0)
        return 1;
    if (test_iir_filter_f64() != 0)
        return 1;
    if (test_replaygain_invalid_contexts() != 0)
        return 1;
    if (test_replaygain() != 0)
        return 1;
    puts("Native Winamp PCM/ReplayGain/IIR tests passed.");
    return 0;
}
