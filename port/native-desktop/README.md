# Winamp native desktop port

This branch builds a native Linux/macOS player host around Winamp's original plugin contracts and original skin/runtime material. It is a porting workstream, not the old `linamp` prototype and not a Wine/Proton wrapper.

## Current native player

- `winamp_native_player` is a Qt 6 desktop host. Qt supplies the native windowing/event-loop layer; the classic UI is drawn from Winamp's original bitmap assets rather than replaced with a generic music-player layout.
- Classic default assets and `.wsz`/`.zip` skins use the original Winamp sprite sheets for transport, seek, volume, pan, equalizer and playlist windows.
- Modern `.wal` skins are loaded through qtWasabi, which runs the original Maki bytecode VM with a portable Qt skin/widget host. It is not the full original Winamp application or the original Wasabi/Tataki window implementation.
- The host loads native `In_Module`, `Out_Module`, DSP and general-purpose plugin implementations: `in_sndfile` decodes supported formats, `out_sdl3` feeds SDL3's native audio stream, `NativeDspPlugin` loads the original `winampDSPGetHeader2`/`ModifySamples` contract, and `NativeGeneralPlugin` loads `winampGetGeneralPurposePlugin` with `init/config/quit`. Native `gen_*.so`/`.dylib` plugins are discovered at startup, with manual load, configure and unload actions in the Winamp system menu. The original `VIS.H` ABI is also hosted natively: visualization modules load through `winampVisGetHeader`, receive the original 576-byte-per-channel spectrum/waveform buffers, and execute `Init/Render/Config/Quit` on the UI timer. The selected module and index persist in preferences; plugins can be selected, configured or stopped from the Winamp system menu. Replacing a visualization does not stop audio playback. The Windows plugin ABI structure layouts are kept as the boundary; PE `.dll` files are not directly loadable.
- The host includes playlist and file metadata handling, an asynchronous media-library scanner/query path, preferences, transport/seek/volume/pan controls and a native 10-band DSP equalizer.
- The visualization pipeline consumes the Winamp `SAAddPCMData` callback and exposes VU, 19-band Modern spectrum/peaks and a 75-band classic spectrum with peak markers, plus the original 75-point oscilloscope data.

## Native core

The build also contains portable implementations of the original PCM conversion, IIR, FFT, Hann/Kaiser window, image/alpha and ReplayGain primitives. These are separate from the still-Windows-specific implementation in `Src/nsutil/main.cpp` and do not yet replace every Intel IPP utility in the source tree.

## Build

From the repository root:

```sh
cmake -S port/native-desktop -B build/native-desktop -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native-desktop --parallel
ctest --test-dir build/native-desktop --output-on-failure
cmake --install build/native-desktop --prefix "$HOME/.local"
```

Requirements include CMake 3.21+, Ninja, a C/C++17 compiler, Qt 6.8+, and LibArchive. SDL3 3.2+ and libsndfile are detected for the native audio modules. The CI workflow builds Linux and macOS targets, runs the core, input/output, DSP, general and visualization plugin tests, and launches the player headlessly with both the bundled classic assets and `Src/resources/skins/Nokia/Nokia_3250.wal`, plus a full playback test with native DSP and another with native VIS `Render` callbacks.

## What is not finished

This does not compile `Src/Winamp/winampv6.vcxproj` or preserve every original Winamp subsystem yet. The original application still has Win32 windowing, COM, DirectX 9, WinMM/ACM, registry, shell and resource dependencies. Existing Windows input/output/DSP/general plugin binaries still need native replacements or wrappers; the loader handles `.so` and `.dylib` modules only.

Wasabi/Maki modern skin execution is available through qtWasabi, but original Tataki/Wasabi windowing, all legacy plugin services, all legacy visualization modes and window services, video, streaming edge cases, media-library services and the complete preference/settings surface remain integration work. macOS app-bundle deployment of Qt/SDL3/libsndfile, signing and a tested Apple Silicon/Intel package are also outstanding.

The Winamp Collaborative License and the licenses of bundled dependencies/assets must be reviewed before distributing modified source or binaries. A successful local/private native build is not, by itself, permission to redistribute it.

