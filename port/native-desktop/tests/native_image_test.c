#include "native_image.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int fail(const char *message) { fprintf(stderr, "FAIL: %s\n", message); return 1; }

int main(void)
{
    const uint8_t source[6] = {1, 2, 3, 4, 5, 6};
    uint8_t copied[6] = {0};
    const uint8_t flipped_expected[6] = {4, 5, 6, 1, 2, 3};
    uint8_t flipped[6] = {0};
    if (nsutil_image_Copy_U8(copied, 3, source, 3, 3, 2) != 0 || memcmp(copied, source, 6) != 0)
        return fail("strided U8 image copy");
    if (nsutil_image_CopyFlipped_U8(flipped, 3, source, 3, 3, 2) != 0 || memcmp(flipped, flipped_expected, 6) != 0)
        return fail("vertical U8 image flip");

    const uint8_t rgb24[6] = {10, 20, 30, 40, 50, 60};
    uint8_t rgb32[8] = {0, 0, 0, 77, 0, 0, 0, 88};
    const uint8_t rgb32_expected[8] = {10, 20, 30, 77, 40, 50, 60, 88};
    if (nsutil_image_Convert_RGB24_RGB32((uint32_t *)rgb32, 8, rgb24, 6, 2, 1) != 0
        || memcmp(rgb32, rgb32_expected, 8) != 0)
        return fail("RGB24 to AC4 copy preserves alpha");

    uint8_t rgb32_flip[8] = {0, 0, 0, 91, 0, 0, 0, 92};
    const uint8_t rgb24_two_rows[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    if (nsutil_image_ConvertFlipped_RGB24_RGB32((uint32_t *)rgb32_flip, 8, rgb24_two_rows, 6, 2, 2) != 0
        || rgb32_flip[0] != 7 || rgb32_flip[1] != 8 || rgb32_flip[2] != 9 || rgb32_flip[4] != 10)
        return fail("flipped RGB24 to AC4 conversion");

    uint32_t palette[256] = {0};
    palette[1] = 0x11223344u; palette[2] = 0x55667788u;
    const uint8_t indices[2] = {1, 2};
    uint32_t palette_output[2] = {0};
    if (nsutil_image_Palette_RGB32(palette_output, 8, indices, 2, 2, 1, palette) != 0
        || palette_output[0] != palette[1] || palette_output[1] != palette[2])
        return fail("indexed palette expansion");

    uint8_t rgba[4] = {200, 100, 50, 128};
    if (nsutil_alpha_Premultiply_RGB32(rgba, 4, 1, 1) != 0
        || rgba[0] != 100 || rgba[1] != 50 || rgba[2] != 25 || rgba[3] != 128)
        return fail("RGBA alpha premultiplication preserves alpha");

    uint8_t gray[4] = {0, 127, 128, 255};
    if (nsutil_alpha_PremultiplyValue_RGB8(gray, 4, 4, 1, 128) != 0
        || gray[0] != 0 || gray[1] != 64 || gray[2] != 64 || gray[3] != 128)
        return fail("constant-alpha scalar premultiplication");

    uint8_t recolor[4] = {10, 20, 30, 77};
    if (nsutil_image_Recolor_RGB32((uint32_t *)recolor, 4, 32768, 65536, 131072, 1, 1) != 0
        || recolor[0] != 20 || recolor[1] != 20 || recolor[2] != 15 || recolor[3] != 77)
        return fail("RGB32 channel recolor preserves alpha");

    const uint8_t y_plane[4] = {128, 128, 128, 128};
    const uint8_t u_plane[1] = {90};
    const uint8_t v_plane[1] = {240};
    const uint8_t *yuv_planes[3] = {y_plane, u_plane, v_plane};
    const size_t yuv_strides[3] = {2, 1, 1};
    uint8_t yuv_rgb[16] = {0};
    if (nsutil_image_Convert_YUV420_RGB32((uint32_t *)yuv_rgb, 8, 2, 2, yuv_planes, yuv_strides) != 0
        || yuv_rgb[0] != 255 || yuv_rgb[1] != 78 || yuv_rgb[2] != 51 || yuv_rgb[3] != 0
        || memcmp(yuv_rgb, yuv_rgb + 8, 8) != 0)
        return fail("YUV420 to RGB conversion and alpha-zero channel");
    if (nsutil_image_Convert_YUV420_RGB32((uint32_t *)yuv_rgb, 8, 1, 2, yuv_planes, yuv_strides) == 0)
        return fail("YUV420 rejects odd dimensions");
    uint8_t blend[4] = {0, 100, 200, 99};
    if (nsutil_image_FillRectAlpha_RGB32((uint32_t *)blend, 4, 1, 1, 0x00ff0000u, 128) != 0
        || blend[0] != 127 || blend[1] != 50 || blend[2] != 100 || blend[3] != 99)
        return fail("RGB32 alpha compositing preserves alpha");

    if (nsutil_image_Copy_U8(NULL, 3, source, 3, 3, 2) == 0)
        return fail("image copy rejects null destination");
    puts("Native Winamp image/alpha tests passed.");
    return 0;
}
