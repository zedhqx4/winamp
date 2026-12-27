#pragma once

#include <stddef.h>
#include <stdint.h>
#include <bfc/platform/export.h>

#if defined(_WIN32)
#  if defined(NSUTIL_EXPORTS)
#    define NSUTIL_IMAGE_EXPORT __declspec(dllexport)
#  else
#    define NSUTIL_IMAGE_EXPORT __declspec(dllimport)
#  endif
#else
#  define NSUTIL_IMAGE_EXPORT DLLEXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Native declarations for the original nsutil image/alpha C ABI.
// The 32-bit pixel storage is fixed-width on LP64 hosts.
NSUTIL_IMAGE_EXPORT int nsutil_image_CopyFlipped_U8(uint8_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height);
NSUTIL_IMAGE_EXPORT int nsutil_image_Copy_U8(uint8_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height);
NSUTIL_IMAGE_EXPORT int nsutil_image_Convert_RGB24_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height);
NSUTIL_IMAGE_EXPORT int nsutil_image_ConvertFlipped_RGB24_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height);
NSUTIL_IMAGE_EXPORT int nsutil_image_Recolor_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t R, uint32_t G, uint32_t B, uint32_t width, uint32_t height);
NSUTIL_IMAGE_EXPORT int nsutil_image_Palette_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height, const uint32_t *palette);
NSUTIL_IMAGE_EXPORT int nsutil_image_PaletteFlipped_RGB32(uint32_t *destination_image, size_t destination_stride, const uint8_t *source_image, size_t source_stride, uint32_t width, uint32_t height, const uint32_t *palette);
NSUTIL_IMAGE_EXPORT int nsutil_alpha_Premultiply_RGB32(void *image, size_t image_stride, int width, int height);
NSUTIL_IMAGE_EXPORT int nsutil_alpha_PremultiplyValue_RGB8(void *image, size_t image_stride, int width, int height, uint8_t alpha);
NSUTIL_IMAGE_EXPORT int nsutil_image_Convert_YUV420_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t width, uint32_t height, const uint8_t *planes[3], const size_t strides[3]);
NSUTIL_IMAGE_EXPORT int nsutil_image_FillRectAlpha_RGB32(uint32_t *destination_image, size_t destination_stride, uint32_t width, uint32_t height, uint32_t color, int alpha);

#ifdef __cplusplus
}
#endif
