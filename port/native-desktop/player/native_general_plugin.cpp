#include "native_general_plugin.h"

#include <utility>

namespace {
using GetGeneralPlugin = winampGeneralPurposePlugin *(WINAMP_PLUGIN_CALL *)(void);

void set_error(std::string *error, const char *message)
{
    if (error)
        *error = message ? message : "Unknown native general plugin error";
}
}

NativeGeneralPlugin::~NativeGeneralPlugin()
{
    unload();
}

bool NativeGeneralPlugin::load(const char *path, std::string *error)
{
    unload();
    if (!path || !*path) {
        set_error(error, "A native general plugin path is required.");
        return false;
    }

    char loaderError[512] = {};
    if (winamp_native_module_open(path, &m_library, loaderError, sizeof(loaderError)) != 0) {
        set_error(error, loaderError);
        return false;
    }

    auto getter = reinterpret_cast<GetGeneralPlugin>(
        winamp_native_module_symbol(m_library, "winampGetGeneralPurposePlugin", loaderError, sizeof(loaderError)));
    if (!getter) {
        set_error(error, loaderError);
        unload();
        return false;
    }

    try {
        m_module = getter();
    } catch (...) {
        set_error(error, "The native general plugin threw while returning its descriptor.");
        unload();
        return false;
    }

    if (!m_module || (m_module->version != GPPHDR_VER && m_module->version != GPPHDR_VER_U)) {
        set_error(error, "The native general plugin reports an unsupported Winamp GEN ABI version.");
        unload();
        return false;
    }

    m_module->hwndParent = nullptr;
    m_module->hDllInstance = nullptr;
    if (m_module->init) {
        int result = GEN_INIT_FAILURE;
        try {
            result = m_module->init();
        } catch (...) {
            set_error(error, "The native general plugin threw during initialization.");
            unload();
            return false;
        }
        if (result != GEN_INIT_SUCCESS) {
            set_error(error, "The native general plugin rejected initialization.");
            unload();
            return false;
        }
    }

    m_initialized = true;
    if (error)
        error->clear();
    return true;
}

void NativeGeneralPlugin::unload()
{
    if (m_initialized && m_module && m_module->quit) {
        try { m_module->quit(); } catch (...) {}
    }
    m_initialized = false;
    m_module = nullptr;
    if (m_library) {
        winamp_native_module_close(m_library);
        m_library = nullptr;
    }
}

void NativeGeneralPlugin::configure()
{
    if (isActive() && m_module->config) {
        try { m_module->config(); } catch (...) {}
    }
}

const char *NativeGeneralPlugin::description() const
{
    if (!m_module || m_module->version != GPPHDR_VER)
        return "";
    return m_module->description ? m_module->description : "";
}

const wchar_t *NativeGeneralPlugin::unicodeDescription() const
{
    if (!m_module || m_module->version != GPPHDR_VER_U)
        return nullptr;
    return reinterpret_cast<const wchar_t *>(m_module->description);
}
