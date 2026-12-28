#include "window.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.141592653589793238462643383279502884;

double bessel_i0_small(double value)
{
    const double y = (value / 3.75) * (value / 3.75);
    double polynomial = 0.0045813;
    polynomial = 0.0360768 + y * polynomial;
    polynomial = 0.2659732 + y * polynomial;
    polynomial = 1.2067492 + y * polynomial;
    polynomial = 3.0899424 + y * polynomial;
    polynomial = 3.5156229 + y * polynomial;
    return 1.0 + y * polynomial;
}

double bessel_i0_large_factor(double value)
{
    const double y = 3.75 / value;
    double polynomial = 0.00392377;
    polynomial = -0.01647633 + y * polynomial;
    polynomial = 0.02635537 + y * polynomial;
    polynomial = -0.02057706 + y * polynomial;
    polynomial = 0.00916281 + y * polynomial;
    polynomial = -0.00157565 + y * polynomial;
    polynomial = 0.00225319 + y * polynomial;
    polynomial = 0.01328592 + y * polynomial;
    return 0.39894228 + y * polynomial;
}

double bessel_i0_ratio(double value, double denominator_argument)
{
    if (denominator_argument < 3.75)
        return bessel_i0_small(value) / bessel_i0_small(denominator_argument);

    const double denominator_factor = bessel_i0_large_factor(denominator_argument);
    if (value < 3.75) {
        return bessel_i0_small(value) * std::sqrt(denominator_argument)
            * std::exp(-denominator_argument) / denominator_factor;
    }

    return std::exp(value - denominator_argument)
        * std::sqrt(denominator_argument / value)
        * (bessel_i0_large_factor(value) / denominator_factor);
}

int validate_window(float *samples, size_t count, size_t minimum_count)
{
    if (!samples || count < minimum_count)
        return -1;
    return 0;
}

} // namespace

extern "C" {

int nsutil_window_Hann_F32_IP(float *signal, size_t number_of_samples)
{
    if (validate_window(signal, number_of_samples, 3) != 0)
        return -1;

    const double denominator = static_cast<double>(number_of_samples - 1);
    for (size_t i = 0; i < number_of_samples; ++i) {
        const double phase = (2.0 * kPi * static_cast<double>(i)) / denominator;
        const float window = static_cast<float>(0.5 - 0.5 * std::cos(phase));
        signal[i] *= window;
    }
    return 0;
}

int nsutil_window_FillHann_F32_IP(float *window, size_t number_of_samples)
{
    if (validate_window(window, number_of_samples, 3) != 0)
        return -1;
    for (size_t i = 0; i < number_of_samples; ++i)
        window[i] = 1.0f;
    return nsutil_window_Hann_F32_IP(window, number_of_samples);
}

int nsutil_window_FillKaiser_F32_IP(float *window, float alpha, size_t number_of_samples)
{
    if (validate_window(window, number_of_samples, 1) != 0 || !std::isfinite(alpha) || alpha < 0.0f)
        return -1;
    if (number_of_samples == 1) {
        window[0] = 1.0f;
        return 0;
    }

    const double midpoint = static_cast<double>(number_of_samples - 1) * 0.5;
    const double beta = static_cast<double>(alpha) * midpoint;
    if (!std::isfinite(beta))
        return -1;

    for (size_t i = 0; i < number_of_samples; ++i) {
        const double offset = static_cast<double>(i) - midpoint;
        const double radicand = std::max(0.0, midpoint * midpoint - offset * offset);
        const double numerator_argument = static_cast<double>(alpha) * std::sqrt(radicand);
        const double value = bessel_i0_ratio(numerator_argument, beta);
        if (!std::isfinite(value))
            return -1;
        window[i] = static_cast<float>(value);
    }
    return 0;
}

int nsutil_window_Multiply_F32_IP(float *signal, const float *window, size_t number_of_samples)
{
    if (!signal || !window)
        return -1;
    for (size_t i = 0; i < number_of_samples; ++i)
        signal[i] *= window[i];
    return 0;
}

} // extern "C"
