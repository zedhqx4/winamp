#pragma once

#include "VIS.H"
#include "native_module.h"
#include "native_visualization.h"

#include <chrono>
#include <string>
#include <vector>

class NativeVisPlugin {
public:
    struct ModuleInfo { int index = 0; std::string description; };

    NativeVisPlugin() = default;
    ~NativeVisPlugin();

    NativeVisPlugin(const NativeVisPlugin &) = delete;
    NativeVisPlugin &operator=(const NativeVisPlugin &) = delete;

    static bool enumerate(const char *path, HWND parent, std::vector<ModuleInfo> *modules, std::string *error = nullptr);
    bool load(const char *path, int moduleIndex, HWND parent, int sampleRate, int channels, std::string *error = nullptr);
    void unload();
    void configure();
    void setAudioInfo(int sampleRate, int channels);
    bool render(const NativeVisualization &visualization);

    bool isActive() const { return m_initialized && m_module != nullptr; }
    const char *description() const { return m_module && m_module->description ? m_module->description : ""; }
    int delayMs() const { return m_delayMs; }
    size_t renderCount() const { return m_renderCount; }

private:
    winamp_native_module *m_library = nullptr;
    winampVisHeader *m_header = nullptr;
    winampVisModule *m_module = nullptr;
    bool m_initialized = false;
    int m_delayMs = 33;
    size_t m_renderCount = 0;
    std::chrono::steady_clock::time_point m_lastRender{};
};
