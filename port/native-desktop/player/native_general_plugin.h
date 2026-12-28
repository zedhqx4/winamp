#pragma once

#include "GEN.H"
#include "native_module.h"

#include <string>

class NativeGeneralPlugin {
public:
    NativeGeneralPlugin() = default;
    ~NativeGeneralPlugin();

    NativeGeneralPlugin(const NativeGeneralPlugin &) = delete;
    NativeGeneralPlugin &operator=(const NativeGeneralPlugin &) = delete;

    bool load(const char *path, std::string *error = nullptr);
    void unload();
    void configure();
    bool isActive() const { return m_initialized && m_module != nullptr; }
    int version() const { return m_module ? m_module->version : 0; }
    const char *description() const;
    const wchar_t *unicodeDescription() const;

private:
    winamp_native_module *m_library = nullptr;
    winampGeneralPurposePlugin *m_module = nullptr;
    bool m_initialized = false;
};
