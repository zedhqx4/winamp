#include "fft.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <new>
#include <vector>

namespace {

struct NativeRealFftF32 {
    size_t length = 0;
    std::vector<std::complex<float>> work;
};

void radix2_forward(std::vector<std::complex<float>> &values)
{
    const size_t length = values.size();

    // In-place bit-reversal permutation.
    size_t reversed = 0;
    for (size_t i = 1; i < length; ++i) {
        size_t bit = length >> 1;
        while (reversed & bit) {
            reversed ^= bit;
            bit >>= 1;
        }
        reversed ^= bit;
        if (i < reversed)
            std::swap(values[i], values[reversed]);
    }

    // Forward transform: exp(-j*2*pi*k/N), with no normalization.
    for (size_t span = 2; span <= length; span <<= 1) {
        const size_t half_span = span >> 1;
        const double angle = -6.283185307179586476925286766559 / static_cast<double>(span);
        const std::complex<float> step(
            static_cast<float>(std::cos(angle)),
            static_cast<float>(std::sin(angle)));

        for (size_t base = 0; base < length; base += span) {
            std::complex<float> twiddle(1.0f, 0.0f);
            for (size_t offset = 0; offset < half_span; ++offset) {
                const std::complex<float> even = values[base + offset];
                const std::complex<float> odd = values[base + offset + half_span] * twiddle;
                values[base + offset] = even + odd;
                values[base + offset + half_span] = even - odd;
                twiddle *= step;
            }
        }

        if (span == length)
            break; // Avoid overflowing span on the final stage.
    }
}

} // namespace

extern "C" {

int nsutil_fft_Create_F32R(nsutil_fft_t *fft, int order, int accuracy)
{
    if (!fft)
        return -1;
    *fft = nullptr;

    // Intel IPP's real FFT uses N = 2^order and supports the three
    // nsutil accuracy hints. Cap allocation at 2^24 samples for safety.
    if (order < 1 || order > 24
        || accuracy < nsutil_fft_none || accuracy > nsutil_fft_accurate)
        return -1;

    try {
        auto *context = new (std::nothrow) NativeRealFftF32;
        if (!context)
            return -1;
        context->length = size_t(1) << static_cast<unsigned>(order);
        try {
            context->work.resize(context->length);
        } catch (...) {
            delete context;
            return -1;
        }
        *fft = context;
        return 0;
    } catch (...) {
        return -1;
    }
}

int nsutil_fft_Forward_F32R_IP(nsutil_fft_t fft, float *signal)
{
    auto *context = static_cast<NativeRealFftF32 *>(fft);
    if (!context || !signal || context->length < 2)
        return -1;

    for (size_t i = 0; i < context->length; ++i)
        context->work[i] = std::complex<float>(signal[i], 0.0f);

    radix2_forward(context->work);

    // Match IPP's in-place Perm layout for even-length real transforms:
    // [Re(0), Re(N/2), Re(1), Im(1), ..., Re(N/2-1), Im(N/2-1)].
    signal[0] = context->work[0].real();
    signal[1] = context->work[context->length / 2].real();
    for (size_t bin = 1; bin < context->length / 2; ++bin) {
        signal[2 * bin] = context->work[bin].real();
        signal[2 * bin + 1] = context->work[bin].imag();
    }
    return 0;
}

int nsutil_fft_Destroy_F32R(nsutil_fft_t *fft)
{
    if (!fft)
        return -1;
    auto *context = static_cast<NativeRealFftF32 *>(*fft);
    if (!context)
        return 0;
    delete context;
    *fft = nullptr;
    return 0;
}

} // extern "C"
