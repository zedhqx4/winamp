#include "native_dsp_plugin.h"

#include <cstdio>
#include <utility>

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

bool NativeDspPlugin::enumerate(const char *path, std::vector<ModuleInfo> *modules, std::string *error)
{
    if (modules)
        modules->clear();
    if (!path || !*path || !modules) {
        set_error(error, "A native DSP plugin path and module list are required.");
        return false;
    }

    winamp_native_module *library = nullptr;
    char loaderError[512] = {};
    if (winamp_native_module_open(path, &library, loaderError, sizeof(loaderError)) != 0) {
        set_error(error, loaderError);
        return false;
    }

    bool success = false;
    auto getter = reinterpret_cast<GetDspHeader>(
        winamp_native_module_symbol(library, "winampDSPGetHeader2", loaderError, sizeof(loaderError)));
    if (!getter) {
        set_error(error, loaderError);
    } else {
        winampDSPHeader *header = getter(nullptr);
        if (!header || header->version < DSP_HDRVER || header->version >= DSP_HDRVER + 0x10 || !header->getModule) {
            set_error(error, "The native DSP plugin has an unsupported Winamp DSP header version.");
        } else {
            for (int index = 0; index < 256; ++index) {
                winampDSPModule *module = header->getModule(index);
                if (!module)
                    break;
                ModuleInfo info;
                info.index = index;
                info.description = module->description && *module->description
                    ? module->description : ("DSP module " + std::to_string(index));
                modules->push_back(std::move(info));
            }
            success = !modules->empty();
            if (!success)
                set_error(error, "The native DSP header does not expose any modules.");
        }
    }

    winamp_native_module_close(library);
    if (success && error)
        error->clear();
    return success;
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

    try {
        m_header = getter(nullptr);
    } catch (...) {
        set_error(error, "The native DSP plugin threw while returning its header.");
        unload();
        return false;
    }
    if (!m_header || m_header->version < DSP_HDRVER || m_header->version >= DSP_HDRVER + 0x10 || !m_header->getModule) {
        set_error(error, "The native DSP plugin has an unsupported Winamp DSP header version.");
        unload();
        return false;
    }

    try {
        m_module = m_header->getModule(moduleIndex);
    } catch (...) {
        set_error(error, "The native DSP plugin threw while enumerating its modules.");
        unload();
        return false;
    }
    if (!m_module || !m_module->ModifySamples) {
        set_error(error, "The requested native DSP module index does not exist or has no ModifySamples callback.");
        unload();
        return false;
    }

    // The native host has no Win32 parent HWND or HINSTANCE. Keep the ABI
    // layout but explicitly pass null platform handles to the plugin.
    m_module->hwndParent = nullptr;
    m_module->hDllInstance = nullptr;
    m_faulted.store(false, std::memory_order_release);
    m_processedBlocks.store(0, std::memory_order_release);
    try {
        if (m_module->Init && m_module->Init(m_module) != 0) {
            set_error(error, "The native DSP plugin rejected initialization.");
            unload();
            return false;
        }
    } catch (...) {
        set_error(error, "The native DSP plugin threw during initialization.");
        if (m_module->Quit) {
            try { m_module->Quit(m_module); } catch (...) {}
        }
        m_module = nullptr;
        m_header = nullptr;
        winamp_native_module_close(m_library);
        m_library = nullptr;
        return false;
    }

    m_initialized = true;
    if (error)
        error->clear();
    return true;
}

void NativeDspPlugin::unload()
{
    if (m_initialized && m_module && m_module->Quit) {
        try { m_module->Quit(m_module); } catch (...) {}
    }
    m_initialized = false;
    m_faulted.store(false, std::memory_order_release);
    m_processedBlocks.store(0, std::memory_order_release);
    m_module = nullptr;
    m_header = nullptr;
    if (m_library) {
        winamp_native_module_close(m_library);
        m_library = nullptr;
    }
}

void NativeDspPlugin::configure()
{
    if (isActive() && m_module->Config) {
        try { m_module->Config(m_module); } catch (...) {}
    }
}

int NativeDspPlugin::process(short int *samples, int frames, int bitsPerSample, int channels, int sampleRate)
{
    if (!isActive() || !samples || frames <= 0)
        return frames;
    if (bitsPerSample <= 0 || channels <= 0 || sampleRate <= 0)
        return frames;
    try {
        const int processed = m_module->ModifySamples(m_module, samples, frames, bitsPerSample, channels, sampleRate);
        if (processed < 0 || processed > frames * 2) {
            m_faulted.store(true, std::memory_order_release);
            return frames;
        }
        m_processedBlocks.fetch_add(1, std::memory_order_acq_rel);
        return processed;
    } catch (...) {
        m_faulted.store(true, std::memory_order_release);
        return frames;
    }
}
