#pragma once

#include <stdint.h>

#define WINAMP_NATIVE_HOST_V1 1u
#define WINAMP_NATIVE_METADATA_V1 1u

typedef struct winamp_native_host_callbacks_v1 {
    uint32_t struct_size;
    uint32_t version;
    void (*post_input_eof)(void *context);
    void *context;
} winamp_native_host_callbacks_v1;

#ifdef __cplusplus
extern "C" {
#endif

// Optional host extension for native plugins. The original In_Module ABI
// remains unchanged; a native host installs these callbacks after dlopen.
int winampNativeSetHostCallbacksV1(const winamp_native_host_callbacks_v1 *callbacks);

#ifdef __cplusplus
}
#endif
