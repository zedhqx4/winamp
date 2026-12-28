# Native desktop port: source and integration audit

## Application boundary

`Src/Winamp/winampv6.vcxproj` remains a Windows application target: Win32 windowing, COM, DirectX 9, WinMM/ACM, shell APIs, resources, registry and Windows system libraries still need replacement. The branch now has a separate `winamp_native_player` executable, a Qt 6 native desktop host which consumes the original input/output plugin ABIs and uses original Winamp bitmap assets for its classic view. It does not yet compile the original Winamp application project unchanged.

## Existing platform code

- The legacy BFC Linux backend under `Src/Wasabi/bfc/platform/linux` uses Xlib, XShm, XPM and X11 drag-and-drop. It is not a Wayland backend.
- The old macOS BFC/Wasabi/Tataki Xcode projects link Carbon and pin an obsolete macOS 10.4 SDK. They are source references, not a modern Cocoa/AppKit backend.
- The new Qt host uses native Qt windowing for Linux/macOS and avoids reusing the Carbon or legacy X11 window implementation.
- qtWasabi supplies a portable Qt skin host and runs the original Maki bytecode VM for Modern skins. Its widgets, XML/UI adapter and window host are new Qt implementations, not the complete original Wasabi/Tataki codebase.
- Replicant's fixed-width foundation types now define 32-bit color/pixel values on LP64 hosts and pointer-sized message parameters; the BFC Linux shim remains legacy platform code.

## Audio, plugins and visualization

- The original Winamp `In_Module`/`Out_Module` layout is the ABI boundary for the native `in_sndfile`/`out_sdl3` modules. The dynamic loader uses `dlopen`/`dlsym`; it does not load PE `.dll` modules.
- ReplayGain keeps the original `gain_analysis.c` algorithm and replaces the IIR/RMS primitives it uses. PCM, FFT, windows and common image/alpha operations have portable implementations; `Src/nsutil/main.cpp` and the remaining IPP utility surface still need a complete audit.
- The Qt host currently contains a native 10-band equalizer and asynchronous media-library implementation. The `SAAddPCMData` path feeds both Modern visualization data (19 spectrum bands, peaks, 75 oscilloscope samples and stereo VU) and a classic 75-column spectrum renderer using the original `SPEC.BMP` palette.
- The headless CTest target generates a WAV, starts the player with the original audio modules and requires EOF plus non-zero visualization data. A second invocation loads the repository's Nokia 3250 `.wal` skin.

## Remaining integration work

- Replace or wrap the original Win32 application services: IPC/message dispatch, windowing, COM/service registration, file associations, registry/preferences, shell/drag-drop and system integration.
- Port the remaining Wasabi/Tataki service and window APIs instead of relying on a partial Qt host for all UI components.
- Add native loaders/host services for arbitrary native DSP and general-purpose modules, and native equivalents for legacy plugin APIs.
- Complete video, streaming, ReplayGain integration into playback, all classic visualization modes, library services, playlist formats and preferences.
- Complete modern macOS dependency bundling, Apple Silicon/Intel packaging, signing and execution tests.
- Review Winamp Collaborative License and all dependency/resource licenses before any redistribution.

## Verification boundary

`port/native-desktop/CMakeLists.txt` builds the native core and the desktop host. CI targets Ubuntu and macOS. No claim of completion should be made until current Linux and macOS workflows pass, the player headless tests pass for classic and Modern skins, and actual desktop/audio behavior has been checked on both operating systems.
