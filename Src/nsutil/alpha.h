#pragma once

#include <stddef.h>
#include <stdint.h>
#include <bfc/platform/export.h>

#if defined(__APPLE__) || defined(__linux__)
#include <foundation/types.h>
#else
#include <bfc/platform/types.h>
#endif

#if defined(_WIN32)
#  if defined(NSUTIL_EXPORTS)
#    define NSUTIL_EXPORT __declspec(dllexport)
#  else
#    define NSUTIL_EXPORT __declspec(dllimport)
#  endif
#else
#  define NSUTIL_EXPORT DLLEXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

NSUTIL_EXPORT int nsutil_alpha_Premultiply_RGB32(void *image, size_t image_stride, int width, int height);
NSUTIL_EXPORT int nsutil_alpha_PremultiplyValue_RGB8(void *image, size_t image_stride, int width, int height, uint8_t alpha);

#ifdef __cplusplus
}
#endif
