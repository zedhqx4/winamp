#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct winamp_native_module winamp_native_module;

// Loads a native .so/.dylib module into the current process.
int winamp_native_module_open(const char *path, winamp_native_module **module, char *error, size_t error_capacity);
void *winamp_native_module_symbol(winamp_native_module *module, const char *symbol, char *error, size_t error_capacity);
void winamp_native_module_close(winamp_native_module *module);

#ifdef __cplusplus
}
#endif
