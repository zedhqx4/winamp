#pragma once

#include <stddef.h>
#include <bfc/platform/export.h>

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

NSUTIL_EXPORT int nsutil_stats_RMS_F32(const float *buffer, size_t num_samples, float *rms);

#ifdef __cplusplus
}
#endif
