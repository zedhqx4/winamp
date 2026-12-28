#include "native_vis_plugin.h"

#include <algorithm>
#include <cstring>

namespace {
using GetVisHeader = winampVisHeader *(WINAMP_PLUGIN_CALL *)(HWND);

void set_error(std::string *error, const char *message)
{
    if (error)
        *error = message ? message : "Unknown native visualization plugin error";
}

bool valid_header(const winampVisHeader *header)
{
    return header && header->version >= 0x101 && header->version <= 0x102 && header->getModule;
}

void copy_channel_data(winampVisModule *module, const NativeVisualization &visualization)
{
    if (module->spectrumNch == 1) {
        const uint8_t *left = visualization.visSpectrumData(0);
        const uint8_t *right = visualization.visSpectrumData(1);
        for (size_t i = 0; i < NativeVisualization::VisDataBytes; ++i) {
            const int a = static_cast<int8_t>(left[i]);
            const int b = static_cast<int8_t>(right[i]);
            module->spectrumData[0][i] = static_cast<uint8_t>(static_cast<int8_t>((a + b) / 2));
        }
    } else if (module->spectrumNch == 2) {
        std::memcpy(module->spectrumData[0], visualization.visSpectrumData(0), NativeVisualization::VisDataBytes);
        std::memcpy(module->spectrumData[1], visualization.visSpectrumData(1), NativeVisualization::VisDataBytes);
    }

    if (module->waveformNch == 1) {
        const uint8_t *left = visualization.visWaveformData(0);
        const uint8_t *right = visualization.visWaveformData(1);
        for (size_t i = 0; i < NativeVisualization::VisDataBytes; ++i) {
            const int a = static_cast<int8_t>(left[i]);
            const int b = static_cast<int8_t>(right[i]);
            module->waveformData[0][i] = static_cast<uint8_t>(static_cast<int8_t>((a + b) / 2));
        }
    } else if (module->waveformNch == 2) {
        std::memcpy(module->waveformData[0], visualization.visWaveformData(0), NativeVisualization::VisDataBytes);
        std::memcpy(module->waveformData[1], visualization.visWaveformData(1), NativeVisualization::VisDataBytes);
    }
}
} // namespace

NativeVisPlugin::~NativeVisPlugin()
{
    unload();
}

bool NativeVisPlugin::enumerate(const char *path, HWND parent, std::vector<ModuleInfo> *modules, std::string *error)
{
    if (modules)
        modules->clear();
    if (!path || !*path || !modules) {
        set_error(error, "A native visualization path and module list are required.");
        return false;
    }

    winamp_native_module *library = nullptr;
    char loaderError[512] = {};
    if (winamp_native_module_open(path, &library, loaderError, sizeof(loaderError)) != 0) {
        set_error(error, loaderError);
        return false;
    }

    auto getter = reinterpret_cast<GetVisHeader>(
        winamp_native_module_symbol(library, "winampVisGetHeader", loaderError, sizeof(loaderError)));
    if (!getter) {
        set_error(error, loaderError);
        winamp_native_module_close(library);
        return false;
    }

    bool success = false;
    try {
        winampVisHeader *header = getter(parent);
        if (!valid_header(header)) {
            set_error(error, "The visualization plugin has an unsupported Winamp VIS header.");
        } else {
            for (int index = 0; index < 256; ++index) {
                winampVisModule *module = header->getModule(index);
                if (!module)
                    break;
                modules->push_back({index, module->description ? module->description : ("Visualization module " + std::to_string(index))});
            }
            success = !modules->empty();
            if (!success)
                set_error(error, "The visualization plugin does not expose any modules.");
        }
    } catch (...) {
        set_error(error, "The visualization plugin threw while enumerating modules.");
    }

    winamp_native_module_close(library);
    if (success && error)
        error->clear();
    return success;
}

bool NativeVisPlugin::load(const char *path, int moduleIndex, HWND parent, int sampleRate, int channels, std::string *error)
{
    unload();
    if (!path || !*path || moduleIndex < 0) {
        set_error(error, "A visualization plugin path and non-negative module index are required.");
        return false;
    }

    char loaderError[512] = {};
    if (winamp_native_module_open(path, &m_library, loaderError, sizeof(loaderError)) != 0) {
        set_error(error, loaderError);
        return false;
    }

    auto getter = reinterpret_cast<GetVisHeader>(
        winamp_native_module_symbol(m_library, "winampVisGetHeader", loaderError, sizeof(loaderError)));
    if (!getter) {
        set_error(error, loaderError);
        unload();
        return false;
    }

    try {
        m_header = getter(parent);
    } catch (...) {
        set_error(error, "The visualization plugin threw while returning its header.");
        unload();
        return false;
    }
    if (!valid_header(m_header)) {
        set_error(error, "The visualization plugin reports an unsupported Winamp VIS header.");
        unload();
        return false;
    }

    try {
        m_module = m_header->getModule(moduleIndex);
    } catch (...) {
        set_error(error, "The visualization plugin threw while selecting its module.");
        unload();
        return false;
    }
    if (!m_module || !m_module->Init || !m_module->Render) {
        set_error(error, "The selected visualization module is missing Init or Render.");
        unload();
        return false;
    }

    m_module->hwndParent = parent;
    m_module->hDllInstance = nullptr;
    m_module->sRate = sampleRate > 0 ? sampleRate : 44100;
    m_module->nCh = channels > 0 ? channels : 2;
    try {
        if (m_module->Init(m_module) != 0) {
            set_error(error, "The visualization plugin rejected initialization.");
            unload();
            return false;
        }
    } catch (...) {
        set_error(error, "The visualization plugin threw during initialization.");
        unload();
        return false;
    }

    if (m_module->spectrumNch < 0 || m_module->spectrumNch > 2
        || m_module->waveformNch < 0 || m_module->waveformNch > 2
        || (m_module->spectrumNch == 0 && m_module->waveformNch == 0)) {
        set_error(error, "The visualization module requested an unsupported spectrum/waveform channel count.");
        m_initialized = true;
        unload();
        return false;
    }

    m_initialized = true;
    m_delayMs = std::clamp(m_module->delayMs > 0 ? m_module->delayMs : 33, 1, 1000);
    m_lastRender = {};
    m_renderCount = 0;
    if (error)
        error->clear();
    return true;
}

void NativeVisPlugin::unload()
{
    if (m_initialized && m_module && m_module->Quit) {
        try { m_module->Quit(m_module); } catch (...) {}
    }
    m_initialized = false;
    m_module = nullptr;
    m_header = nullptr;
    m_renderCount = 0;
    if (m_library) {
        winamp_native_module_close(m_library);
        m_library = nullptr;
    }
}

void NativeVisPlugin::configure()
{
    if (isActive() && m_module->Config) {
        try { m_module->Config(m_module); } catch (...) {}
    }
}

void NativeVisPlugin::setAudioInfo(int sampleRate, int channels)
{
    if (!isActive())
        return;
    if (sampleRate > 0) {
        m_module->sRate = sampleRate;
    }
    if (channels > 0) {
        m_module->nCh = channels;
    }
}

bool NativeVisPlugin::render(const NativeVisualization &visualization)
{
    if (!isActive())
        return false;
    const auto now = std::chrono::steady_clock::now();
    if (m_lastRender.time_since_epoch().count() != 0
        && std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastRender).count() < m_delayMs)
        return true;
    copy_channel_data(m_module, visualization);
    m_lastRender = now;
    try {
        if (m_module->Render(m_module) != 0)
            return false;
    } catch (...) {
        return false;
    }
    ++m_renderCount;
    return true;
}
