#include "gain_analysis.h"
#include "iir.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fail(const char *message)
{
    fprintf(stderr, "FAIL: %s\n", message);
    return 1;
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
    if (test_iir_filter() != 0)
        return 1;
    if (test_iir_filter_f64() != 0)
        return 1;
    if (test_replaygain() != 0)
        return 1;
    puts("Native ReplayGain/IIR tests passed.");
    return 0;
}
