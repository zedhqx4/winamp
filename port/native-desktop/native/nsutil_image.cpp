#include "native_image.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace {

int valid_image(const void *destination, size_t destination_stride, const void *source, size_t source_stride,
                uint32_t width, uint32_t height, size_t destination_pixel_size, size_t source_pixel_size)
{
    if (!destination || !source || width == 0 || height == 0)
        return -1;
    if (width > std::numeric_limits<size_t>::max() / destination_pixel_size
        || width > std::numeric_limits<size_t>::max() / source_pixel_size)
        return -1;
    if (destination_stride < static_cast<size_t>(width) * destination_pixel_size
        || source_stride < static_cast<size_t>(width) * source_pixel_size
        || destination_stride > std::numeric_limits<size_t>::max() / height
        || source_stride > std::numeric_limits<size_t>::max() / height)
        return -1;
    return 0;
}

int copy_u8(uint8_t *destination, size_t destination_stride, const uint8_t *source, size_t source_stride,
            uint32_t width, uint32_t height, bool flip_vertical)
{
    if (valid_image(destination, destination_stride, source, source_stride, width, height, 1, 1) != 0)
        return -1;
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t source_y = flip_vertical ? (height - 1 - y) : y;
        std::memmove(destination + static_cast<size_t>(y) * destination_stride,
                     source + static_cast<size_t>(source_y) * source_stride, width);
    }
    return 0;
}

int convert_rgb24_rgb32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image,
                        size_t source_stride, uint32_t width, uint32_t height, bool flip_vertical)
{
    auto *destination = reinterpret_cast<uint8_t *>(destination_image);
    if (valid_image(destination, destination_stride, source_image, source_stride, width, height, 4, 3) != 0)
        return -1;

    // IPP's C3AC4 conversion copies the three color channels and leaves
    // the fourth (alpha) channel untouched.
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t source_y = flip_vertical ? (height - 1 - y) : y;
        uint8_t *dst = destination + static_cast<size_t>(y) * destination_stride;
        const uint8_t *src = source_image + static_cast<size_t>(source_y) * source_stride;
        for (uint32_t x = 0; x < width; ++x)
            std::memcpy(dst + static_cast<size_t>(x) * 4, src + static_cast<size_t>(x) * 3, 3);
    }
    return 0;
}

int palette_rgb32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image,
                  size_t source_stride, uint32_t width, uint32_t height, const uint32_t *palette, bool flip_vertical)
{
    auto *destination = reinterpret_cast<uint8_t *>(destination_image);
    if (!palette || valid_image(destination, destination_stride, source_image, source_stride, width, height, 4, 1) != 0)
        return -1;
    for (uint32_t y = 0; y < height; ++y) {
        const uint32_t source_y = flip_vertical ? (height - 1 - y) : y;
        uint8_t *dst = destination + static_cast<size_t>(y) * destination_stride;
        const uint8_t *src = source_image + static_cast<size_t>(source_y) * source_stride;
        for (uint32_t x = 0; x < width; ++x)
            std::memcpy(dst + static_cast<size_t>(x) * sizeof(uint32_t), palette + src[x], sizeof(uint32_t));
    }
    return 0;
}

} // namespace

extern "C" {

int nsutil_image_CopyFlipped_U8(uint8_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height)
{
    return copy_u8(destination_image, destination_stride, source_image, source_stride, width, height, true);
}

int nsutil_image_Copy_U8(uint8_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height)
{
    return copy_u8(destination_image, destination_stride, source_image, source_stride, width, height, false);
}

int nsutil_image_Convert_RGB24_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height)
{
    return convert_rgb24_rgb32(destination_image, destination_stride, source_image, source_stride, width, height, false);
}

int nsutil_image_ConvertFlipped_RGB24_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height)
{
    return convert_rgb24_rgb32(destination_image, destination_stride, source_image, source_stride, width, height, true);
}

int nsutil_image_Palette_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height, const uint32_t *palette)
{
    return palette_rgb32(destination_image, destination_stride, source_image, source_stride, width, height, palette, false);
}

int nsutil_image_PaletteFlipped_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height, const uint32_t *palette)
{
    return palette_rgb32(destination_image, destination_stride, source_image, source_stride, width, height, palette, true);
}

int nsutil_alpha_Premultiply_RGB32(void *image, size_t image_stride, int width, int height)
{
    if (!image || width <= 0 || height <= 0 || image_stride < static_cast<size_t>(width) * 4)
        return -1;
    auto *pixels = static_cast<uint8_t *>(image);
    for (int y = 0; y < height; ++y) {
        uint8_t *row = pixels + static_cast<size_t>(y) * image_stride;
        for (int x = 0; x < width; ++x) {
            uint8_t *pixel = row + static_cast<size_t>(x) * 4;
            const unsigned alpha = pixel[3];
            for (int channel = 0; channel < 3; ++channel)
                pixel[channel] = static_cast<uint8_t>((static_cast<unsigned>(pixel[channel]) * alpha + 127u) / 255u);
        }
    }
    return 0;
}

int nsutil_alpha_PremultiplyValue_RGB8(void *image, size_t image_stride, int width, int height, uint8_t alpha)
{
    if (!image || width <= 0 || height <= 0 || image_stride < static_cast<size_t>(width))
        return -1;
    auto *pixels = static_cast<uint8_t *>(image);
    for (int y = 0; y < height; ++y) {
        uint8_t *row = pixels + static_cast<size_t>(y) * image_stride;
        for (int x = 0; x < width; ++x)
            row[x] = static_cast<uint8_t>((static_cast<unsigned>(row[x]) * alpha + 127u) / 255u);
    }
    return 0;
}

int nsutil_image_Recolor_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t R, uint32_t G, uint32_t B, uint32_t width, uint32_t height)
{
    auto *destination = reinterpret_cast<uint8_t *>(destination_image);
    if (!destination_image || width == 0 || height == 0 || width > std::numeric_limits<size_t>::max() / 4
        || destination_stride < static_cast<size_t>(width) * 4)
        return -1;

    // Match the original IPP ColorTwist diagonal matrix, including its
    // B/G/R coefficient order. The AC4 operation leaves alpha unchanged.
    const double gains[3] = {
        static_cast<double>(B) / 65536.0,
        static_cast<double>(G) / 65536.0,
        static_cast<double>(R) / 65536.0
    };
    for (uint32_t y = 0; y < height; ++y) {
        uint8_t *row = destination + static_cast<size_t>(y) * destination_stride;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t *pixel = row + static_cast<size_t>(x) * 4;
            for (int channel = 0; channel < 3; ++channel) {
                const double value = static_cast<double>(pixel[channel]) * gains[channel];
                const long rounded = std::lround(value);
                pixel[channel] = static_cast<uint8_t>(std::clamp(rounded, 0L, 255L));
            }
        }
    }
    return 0;
}

int nsutil_image_Convert_YUV420_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t width, uint32_t height, const uint8_t *planes[3], const size_t strides[3])
{
    auto *destination = reinterpret_cast<uint8_t *>(destination_image);
    if (!destination_image || !planes || !strides || !planes[0] || !planes[1] || !planes[2]
        || width < 2 || height < 2 || (width & 1u) != 0 || (height & 1u) != 0
        || width > std::numeric_limits<size_t>::max() / 4
        || destination_stride < static_cast<size_t>(width) * 4
        || strides[0] < width || strides[1] < width / 2 || strides[2] < width / 2)
        return -1;

    // Intel IPP's YUV420ToRGB uses the Y'UV equations documented for IPP.
    // Each U/V sample is shared by the corresponding 2x2 luma block.
    // P3AC4R writes RGB plus an alpha byte set to zero.
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t *y_row = planes[0] + static_cast<size_t>(y) * strides[0];
        const uint8_t *u_row = planes[1] + static_cast<size_t>(y / 2) * strides[1];
        const uint8_t *v_row = planes[2] + static_cast<size_t>(y / 2) * strides[2];
        uint8_t *dst = destination + static_cast<size_t>(y) * destination_stride;
        for (uint32_t x = 0; x < width; ++x) {
            const double luma = y_row[x];
            const double u = static_cast<double>(u_row[x / 2]) - 128.0;
            const double v = static_cast<double>(v_row[x / 2]) - 128.0;
            const long red = std::lround(luma + 1.140 * v);
            const long green = std::lround(luma - 0.394 * u - 0.581 * v);
            const long blue = std::lround(luma + 2.032 * u);
            uint8_t *pixel = dst + static_cast<size_t>(x) * 4;
            pixel[0] = static_cast<uint8_t>(std::clamp(red, 0L, 255L));
            pixel[1] = static_cast<uint8_t>(std::clamp(green, 0L, 255L));
            pixel[2] = static_cast<uint8_t>(std::clamp(blue, 0L, 255L));
            pixel[3] = 0;
        }
    }
    return 0;
}

int nsutil_image_FillRectAlpha_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t width, uint32_t height, uint32_t color, int alpha)
{
    auto *destination = reinterpret_cast<uint8_t *>(destination_image);
    if (!destination_image || width == 0 || height == 0 || width > std::numeric_limits<size_t>::max() / 4
        || destination_stride < static_cast<size_t>(width) * 4)
        return -1;

    const unsigned opacity = static_cast<unsigned>(std::clamp(alpha, 0, 255));
    const unsigned inverse = 255u - opacity;
    const unsigned source[3] = {
        (color >> 16) & 0xffu,
        (color >> 8) & 0xffu,
        color & 0xffu
    };

    for (uint32_t y = 0; y < height; ++y) {
        uint8_t *row = destination + static_cast<size_t>(y) * destination_stride;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t *pixel = row + static_cast<size_t>(x) * 4;
            for (int channel = 0; channel < 3; ++channel) {
                const unsigned background = pixel[channel];
                const unsigned premultiplied_background = (background * inverse + 127u) / 255u;
                // The original IPP path builds the premultiplied source color
                // with integer division before adding it to the background.
                const unsigned premultiplied_source = (source[channel] * opacity) / 255u;
                pixel[channel] = static_cast<uint8_t>(std::min(255u, premultiplied_background + premultiplied_source));
            }
        }
    }
    return 0;
}

} // extern "C"
