# Native desktop port: first original runtime component

This directory is the native Linux/macOS build entry point for the port. It does not route through the existing Qt Linamp prototype and does not use Wine or Proton.

## What this build currently contains

- The original `Src/ReplayGainAnalysis/gain_analysis.c` implementation and public C API.
- The original `nsutil` PCM conversion API, Hann/Kaiser windows, image copy/flip, RGB24-to-AC4, palette expansion, RGB recolor, YUV420-to-RGB, and alpha/compositing operations, backed natively without Intel IPP or x86 intrinsics.
- Fixed-width Replicant foundation types for Linux x86_64/aarch64 and macOS LP64, including 32-bit `RGB32`/`DWORD`/`LONG` and pointer-sized message parameters. Packed 24-bit PCM is decoded with explicit 32-bit sign extension, avoiding the Windows `long` versus LP64 `long` mismatch.
- A portable implementation of the `nsutil` single-precision/double-precision IIR primitives used by ReplayGain, plus the RMS primitive used by the original analyzer.
- The original Winamp `Out_Module`, `In_Module`, DSP, and general-purpose plugin descriptors in `Src/Winamp/OUT.H`, `IN2.H`, `DSP.H`, and `GEN.H`, with platform-neutral opaque window/instance handles and native calling-convention macros. The case-sensitive `IN2.H` include is fixed.
- A native `in_sndfile` Winamp input module when `libsndfile` is available. It uses the original `In_Module` ABI, decodes WAV/AIFF/FLAC/Ogg/Opus and other libsndfile-supported formats to interleaved 16-bit PCM, wires the original DSP and visualization callbacks, handles pause/seek/metadata and posts EOF through the native host extension while preserving the original `In_Module` layout.
- A POSIX module loader using `dlopen`/`dlsym`/`dlclose`, plus compiled fixture tests that load native input and output modules and exercise the original callback contracts.
- A native `out_sdl3` Winamp output module when SDL3 3.2+ is available. It implements the original `Out_Module`, accepts 8/16/24/32-bit interleaved PCM, converts through the native `nsutil` PCM path to float, and feeds an SDL3 audio stream for native Linux/macOS device output. Volume, pan, pause, flush, queued-byte reporting and playback clocks are implemented.
- A native test executable covering Hann and Kaiser coefficient checks, window multiplication and invalid-parameter checks, image stride/copy/flip tests, AC4 alpha preservation, palette expansion, recolor, YUV420 conversion, compositing, LP64 type-width and GUID assertions, 8/16/24/32-bit PCM conversion and round-trip checks, signed/unsigned 8-bit expansion, gain saturation, F32 IIR impulse response and reset, F64 identity response and reset, streaming stereo ReplayGain analysis, result validity, and rejection of unsupported sample rates. A C11 header smoke test checks the published plugin ABI constants and field ordering. When SDL3 is present, a module-loader test runs `out_sdl3` against SDL's dummy audio device. When both SDL3 and libsndfile are present, an end-to-end test creates a 100 ms WAV fixture, connects `in_sndfile` to `out_sdl3` through the original `In_Module`/`Out_Module` callbacks, exercises metadata and playback, drains the output queue, and verifies the native EOF callback. An additional module-loader probe validates the real `out_sdl3` descriptor. Dynamic-module tests validate input and output descriptors, their versions and function tables, input recognition/play/pause/seek/metadata/stop, output open/write/pause/flush/close, symbol lookup, and loader failure paths.

The portable window backend follows Intel IPP's Hann and Kaiser equations; its 8-point reference values are checked in the test suite. The image backend keeps IPP's AC4 convention (the fourth channel is not touched by C3AC4 copy, alpha premultiplication, recolor, and blending; YUV420 P3AC4 writes alpha zero). The YUV420 path requires even dimensions rather than silently discarding the last row/column.

The portable IIR backend follows the original IPP tap layout: numerator taps B0..Bn followed by denominator taps A0..An. The IPP-dependent Windows implementation remains in `Src/nsutil/iir.cpp` for the existing Windows build.

## Build on Linux or macOS

From the repository root:

```sh
cmake -S port/native-desktop -B build/native-desktop -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native-desktop --parallel
ctest --test-dir build/native-desktop --output-on-failure
```

The install target includes the ReplayGain, PCM, IIR, and window APIs, native image/module headers, and the minimal Wasabi export header they require.

Install to a user prefix:

```sh
cmake --install build/native-desktop --prefix "$HOME/.local"
```

Requirements: CMake 3.21+, Ninja, and a C/C++ compiler. SDL3 3.2+ and libsndfile are detected optionally; when found, the native `out_sdl3` and `in_sndfile` modules are built and installed under `lib/winamp/plugins`. The portable core itself has no Qt, FFmpeg, Intel IPP, x86 intrinsics, or platform GUI dependency.

## Scope boundary

The input/output ABI tests are bridges for newly compiled native modules; they do not make existing Windows `.dll` plugins loadable on Linux/macOS. The current loader supports `.so` and `.dylib` modules only. The SDL3 output and libsndfile input plugins are in the build graph; they still require successful Linux and macOS CI runs before they can be considered verified. Original Windows input/output plugins still need their platform-specific dependencies replaced or wrapped.

This is a real original Winamp module moved onto a native build path, not a finished player. The Winamp application entry point still has extensive Win32 windowing, COM, DirectX, WinMM, registry, and resource dependencies. Those are not hidden behind Wine or replaced by the Linamp prototype. The Wasabi/Maki skin runtime and the player host still need to be integrated into the native application architecture.