# Native desktop port: source portability audit

## Application boundary

`Src/Winamp/winampv6.vcxproj` is a Windows application target, not a portable front end. It contains hundreds of compile units and depends on Win32 windowing, COM, DirectX 9, WinMM/ACM, shell APIs, Win32 resources, and Windows-specific libraries. The native core target added here does not build or replace that application yet.

## Existing platform code

- Wasabi/BFC has an old Linux implementation under `Src/Wasabi/bfc/platform/linux`. It uses Xlib, XShm, XPM, X resources, and X11 drag-and-drop. It is not a Wayland backend and depends on the legacy `LINUX` preprocessor branch.
- The old macOS BFC/Wasabi/Tataki Xcode projects link `Carbon.framework` and pin `SDKROOT` to `/Developer/SDKs/MacOSX10.4u.sdk`. Their window and canvas code uses Carbon `HIWindowRef`, QuickDraw and Carbon Event Loop APIs. These are source references, not a current Cocoa/AppKit build.
- Several newer Replicant Xcode projects target macOS 10.6, but that does not make the Winamp application target or old Wasabi UI stack modern macOS-compatible.
- The foundation type selector referenced missing Linux/macOS architecture headers. This branch adds fixed-width Linux x86_64/aarch64 and macOS LP64 definitions; `RGB32`, `DWORD`, `LONG`, and `COLORREF` are now explicitly 32-bit, while message parameters are pointer-sized. The legacy Linux shim remains X11-specific.
- The repository has many Visual Studio project files and resources but no CMake target for `Src/Winamp`.

## Third-party and numerical dependencies

`Src/nsutil/main.cpp` is a second major IPP dependency beyond ReplayGain. The native target now replaces the common image copy/flip, RGB24-to-AC4, palette, recolor, YUV420, alpha/compositing and Hann/Kaiser window operations, as well as PCM, IIR and RMS. The original `nsutil/main.cpp` still owns the Windows/IPP implementation, and its FFT backend is not yet ported to the native target.

## Port decisions in this branch

- Keep the original Winamp C APIs and structure layouts as the compatibility boundary where they can be preserved.
- Native `.so` and `.dylib` modules are loaded through `dlopen`/`dlsym`. A Windows `.dll` is not a native module and is not made loadable by this work.
- Preserve the original `gain_analysis.c` implementation. Replace its IPP IIR/RMS primitives with native implementations rather than rewriting the ReplayGain algorithm.
- Preserve the original `nsutil_pcm_*` API but avoid the Windows `long` width assumption for packed 24-bit audio.
- Keep `RGB32`, `DWORD`, `LONG`, and `COLORREF` 32-bit on LP64 platforms; Winamp's Windows ABI is LLP64 and must not silently become 64-bit pixel storage on Linux/macOS.
- Do not reuse the Carbon UI backend as the macOS destination. A modern native UI/window backend is still required.
- Evaluate qtWasabi as a candidate for the Wasabi/Maki skin subsystem only; it is not the complete Winamp application.

## Current build boundary

`port/native-desktop/CMakeLists.txt` currently builds the original ReplayGain source with native PCM/IIR/RMS primitives and tests the native input/output plugin descriptors and module loader. It is an incremental native core, not yet an executable Winamp player. No macOS build has been run in this environment.