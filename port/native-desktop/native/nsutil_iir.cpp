#include "iir.h"
#include "stats.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

template <typename Sample>
struct IirState {
    int order;
    Sample *taps;
    Sample *input_delay;
    Sample *output_delay;
};

template <typename Sample>
IirState<Sample> *create_state(const Sample *coefficients, int order)
{
    if (!coefficients || order <= 0)
        return nullptr;

    const Sample a0 = coefficients[order + 1];
    if (!std::isfinite(static_cast<double>(a0)) || a0 == Sample(0))
        return nullptr;

    auto *state = static_cast<IirState<Sample> *>(std::calloc(1, sizeof(IirState<Sample>)));
    if (!state)
        return nullptr;

    const size_t tap_count = static_cast<size_t>(2) * static_cast<size_t>(order + 1);
    state->taps = static_cast<Sample *>(std::malloc(tap_count * sizeof(Sample)));
    state->input_delay = static_cast<Sample *>(std::calloc(static_cast<size_t>(order), sizeof(Sample)));
    state->output_delay = static_cast<Sample *>(std::calloc(static_cast<size_t>(order), sizeof(Sample)));
    if (!state->taps || !state->input_delay || !state->output_delay) {
        std::free(state->taps);
        std::free(state->input_delay);
        std::free(state->output_delay);
        std::free(state);
        return nullptr;
    }

    state->order = order;
    std::memcpy(state->taps, coefficients, tap_count * sizeof(Sample));
    return state;
}

template <typename Sample>
int filter_samples(IirState<Sample> *state, const Sample *input, Sample *output, int count)
{
    if (!state || !input || !output || count < 0)
        return -1;

    const int order = state->order;
    const Sample *b = state->taps;
    const Sample *a = state->taps + order + 1;
    const Sample a0 = a[0];
    if (a0 == Sample(0))
        return -1;

    for (int n = 0; n < count; ++n) {
        const Sample current_input = input[n];
        Sample accumulator = b[0] * current_input;

        for (int tap = 1; tap <= order; ++tap)
            accumulator += b[tap] * state->input_delay[tap - 1];

        for (int tap = 1; tap <= order; ++tap)
            accumulator -= a[tap] * state->output_delay[tap - 1];

        const Sample current_output = accumulator / a0;
        output[n] = current_output;

        for (int delay = order - 1; delay > 0; --delay) {
            state->input_delay[delay] = state->input_delay[delay - 1];
            state->output_delay[delay] = state->output_delay[delay - 1];
        }
        state->input_delay[0] = current_input;
        state->output_delay[0] = current_output;
    }

    return 0;
}

template <typename Sample>
int reset_state(IirState<Sample> *state)
{
    if (!state)
        return -1;
    std::memset(state->input_delay, 0, static_cast<size_t>(state->order) * sizeof(Sample));
    std::memset(state->output_delay, 0, static_cast<size_t>(state->order) * sizeof(Sample));
    return 0;
}

template <typename Sample>
int destroy_state(IirState<Sample> *state)
{
    if (!state)
        return 0;
    std::free(state->taps);
    std::free(state->input_delay);
    std::free(state->output_delay);
    std::free(state);
    return 0;
}

} // namespace

extern "C" {

int nsutil_iir_Create_F32(const float *coefficients, int order, nsutil_iir_t *out_iir)
{
    if (!out_iir)
        return -1;
    *out_iir = create_state(coefficients, order);
    return *out_iir ? 0 : -1;
}

int nsutil_iir_Reset_F32(nsutil_iir_t iir)
{
    return reset_state(static_cast<IirState<float> *>(iir));
}

int nsutil_iir_Filter_F32_IP(nsutil_iir_t iir, float *samples, int num_samples)
{
    return filter_samples(static_cast<IirState<float> *>(iir), samples, samples, num_samples);
}

int nsutil_iir_Filter_F32(nsutil_iir_t iir, const float *input, float *output, int num_samples)
{
    return filter_samples(static_cast<IirState<float> *>(iir), input, output, num_samples);
}

int nsutil_iir_Destroy_F32(nsutil_iir_t iir)
{
    return destroy_state(static_cast<IirState<float> *>(iir));
}

int nsutil_iir_Create_F64(const double *coefficients, int order, nsutil_iir_t *out_iir)
{
    if (!out_iir)
        return -1;
    *out_iir = create_state(coefficients, order);
    return *out_iir ? 0 : -1;
}

int nsutil_iir_Reset_F64(nsutil_iir_t iir)
{
    return reset_state(static_cast<IirState<double> *>(iir));
}

int nsutil_iir_Filter_F64_IP(nsutil_iir_t iir, double *samples, int num_samples)
{
    return filter_samples(static_cast<IirState<double> *>(iir), samples, samples, num_samples);
}

int nsutil_iir_Filter_F64(nsutil_iir_t iir, const double *input, double *output, int num_samples)
{
    return filter_samples(static_cast<IirState<double> *>(iir), input, output, num_samples);
}

int nsutil_iir_Destroy_F64(nsutil_iir_t iir)
{
    return destroy_state(static_cast<IirState<double> *>(iir));
}

int nsutil_stats_RMS_F32(const float *buffer, size_t num_samples, float *rms)
{
    if (!buffer || !rms || num_samples == 0)
        return -1;

    double sum_of_squares = 0.0;
    for (size_t i = 0; i < num_samples; ++i) {
        const double sample = static_cast<double>(buffer[i]);
        sum_of_squares += sample * sample;
    }

    *rms = static_cast<float>(std::sqrt(sum_of_squares));
    return 0;
}

} // extern "C"
