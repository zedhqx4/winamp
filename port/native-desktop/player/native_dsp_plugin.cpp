#include "native_dsp_plugin.h"

#include <cstdio>

namespace {
using GetDspHeader = winampDSPHeader *(WINAMP_PLUGIN_CALL *)(HWND);

void set_error(std::string *error, const char *message)
{
    if (error)
        *error = message ? message : "Unknown native DSP plugin error";
}
}

NativeDspPlugin::~NativeDspPlugin()
{
    unload();
}

bool NativeDspPlugin::load(const char *path, int moduleIndex, std::string *error)
{
    unload();
    if (!path || !*path || moduleIndex < 0) {
        set_error(error, "A native DSP plugin path and non-negative module index are required.");
        return false;
    }

    char loaderError[512] = {};
    if (winamp_native_module_open(path, &m_library, loaderError, sizeof(loaderError)) != 0) {
        set_error(error, loaderError);
        return false;
    }

    auto getter = reinterpret_cast<GetDspHeader>(
        winamp_native_module_symbol(m_library, "winampDSPGetHeader2", loaderError, sizeof(loaderError)));
    if (!getter) {
        set_error(error, loaderError);
        unload();
        return false;
    }

    m_header = getter(nullptr);
    if (!m_header || m_header->version < DSP_HDRVER || m_header->version >= DSP_HDRVER + 0x10 || !m_header->getModule) {
        set_error(error, "The native DSP plugin has an unsupported Winamp DSP header version.");
        unload();
        return false;
    }

    m_module = m_header->getModule(moduleIndex);
    if (!m_module || !m_module->ModifySamples) {
        set_error(error, "The requested native DSP module index does not exist or has no ModifySamples callback.");
        unload();
        return false;
    }

    // The native host has no Win32 parent HWND or HINSTANCE. Keep the ABI
    // layout but explicitly pass null platform handles to the plugin.
    m_module->hwndParent = nullptr;
    m_module->hDllInstance = nullptr;
    if (m_module->Init && m_module->Init(m_module) != 0) {
        set_error(error, "The native DSP plugin rejected initialization.");
        unload();
        return false;
    }

    m_initialized = true;
    if (error)
        error->clear();
    return true;
}

void NativeDspPlugin::unload()
{
    if (m_initialized && m_module && m_module->Quit)
        m_module->Quit(m_module);
    m_initialized = false;
    m_module = nullptr;
    m_header = nullptr;
    if (m_library) {
        winamp_native_module_close(m_library);
        m_library = nullptr;
    }
}

void NativeDspPlugin::configure()
{
    if (isActive() && m_module->Config)
        m_module->Config(m_module);
}

int NativeDspPlugin::process(short int *samples, int frames, int bitsPerSample, int channels, int sampleRate)
{
    if (!isActive() || !samples || frames <= 0)
        return frames;
    if (bitsPerSample <= 0 || channels <= 0 || sampleRate <= 0)
        return frames;
    return m_module->ModifySamples(m_module, samples, frames, bitsPerSample, channels, sampleRate);
}
