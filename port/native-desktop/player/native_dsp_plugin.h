#pragma once

#include "DSP.H"
#include "native_module.h"

#include <atomic>
#include <string>
#include <vector>

class NativeDspPlugin {
public:
    NativeDspPlugin() = default;
    ~NativeDspPlugin();

    NativeDspPlugin(const NativeDspPlugin &) = delete;
    NativeDspPlugin &operator=(const NativeDspPlugin &) = delete;

    struct ModuleInfo { int index = 0; std::string description; };

    static bool enumerate(const char *path, std::vector<ModuleInfo> *modules, std::string *error = nullptr);
    bool load(const char *path, int moduleIndex, std::string *error = nullptr);
    void unload();
    void configure();
    bool isActive() const { return m_initialized && m_module != nullptr && !m_faulted.load(std::memory_order_acquire); }
    size_t processedBlocks() const { return m_processedBlocks.load(std::memory_order_acquire); }
    const char *description() const { return m_module && m_module->description ? m_module->description : ""; }
    int process(short int *samples, int frames, int bitsPerSample, int channels, int sampleRate);

private:
    winamp_native_module *m_library = nullptr;
    winampDSPHeader *m_header = nullptr;
    winampDSPModule *m_module = nullptr;
    bool m_initialized = false;
    std::atomic<bool> m_faulted{false};
    std::atomic<size_t> m_processedBlocks{0};
};
