#include "native_image.h"

#include <algorithm>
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
        || source_stride < static_cast<size_t>(width) * source_pixel_size)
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
        auto *dst = reinterpret_cast<uint32_t *>(destination + static_cast<size_t>(y) * destination_stride);
        const uint8_t *src = source_image + static_cast<size_t>(source_y) * source_stride;
        for (uint32_t x = 0; x < width; ++x)
            std::memcpy(dst + x, palette + src[x], sizeof(uint32_t));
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
                const unsigned premultiplied_source = (source[channel] * opacity) / 255u;
                pixel[channel] = static_cast<uint8_t>(std::min(255u, premultiplied_background + premultiplied_source));
            }
        }
    }
    return 0;
}

} // extern "C"
