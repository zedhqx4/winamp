#include "native_module.h"

#include <dlfcn.h>
#include <cstdio>
#include <new>

struct winamp_native_module {
    void *handle;
};

namespace {
void set_error(char *buffer, size_t capacity, const char *message)
{
    if (buffer && capacity)
        std::snprintf(buffer, capacity, "%s", message ? message : "Unknown dynamic loader error");
}
}

extern "C" {

int winamp_native_module_open(const char *path, winamp_native_module **module, char *error, size_t error_capacity)
{
    if (!module)
        return -1;
    *module = nullptr;
    if (!path || !path[0]) {
        set_error(error, error_capacity, "A module path is required");
        return -1;
    }

    dlerror();
    void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        set_error(error, error_capacity, dlerror());
        return -1;
    }

    auto *loaded = new (std::nothrow) winamp_native_module{handle};
    if (!loaded) {
        dlclose(handle);
        set_error(error, error_capacity, "Could not allocate native module state");
        return -1;
    }

    *module = loaded;
    if (error && error_capacity)
        error[0] = '\0';
    return 0;
}

void *winamp_native_module_symbol(winamp_native_module *module, const char *symbol, char *error, size_t error_capacity)
{
    if (!module || !module->handle || !symbol || !symbol[0]) {
        set_error(error, error_capacity, "A loaded module and symbol name are required");
        return nullptr;
    }

    dlerror();
    void *address = dlsym(module->handle, symbol);
    const char *loader_error = dlerror();
    if (loader_error) {
        set_error(error, error_capacity, loader_error);
        return nullptr;
    }

    if (error && error_capacity)
        error[0] = '\0';
    return address;
}

void winamp_native_module_close(winamp_native_module *module)
{
    if (!module)
        return;
    if (module->handle)
        dlclose(module->handle);
    delete module;
}

} // extern "C"
