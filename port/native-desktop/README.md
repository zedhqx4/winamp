# Native desktop port: first original runtime component

This directory is the native Linux/macOS build entry point for the port. It does not route through the existing Qt Linamp prototype and does not use Wine or Proton.

## What this build currently contains

- The original `Src/ReplayGainAnalysis/gain_analysis.c` implementation and public C API.
- The original `nsutil` PCM conversion API and Hann/Kaiser window functions, backed natively without Intel IPP or x86 intrinsics. Packed 24-bit PCM is decoded with explicit 32-bit sign extension, avoiding the Windows `long` versus LP64 `long` mismatch.
- A portable implementation of the `nsutil` single-precision/double-precision IIR primitives used by ReplayGain, plus the RMS primitive used by the original analyzer.
- The original Winamp `Out_Module`, `In_Module`, DSP, and general-purpose plugin descriptors in `Src/Winamp/OUT.H`, `IN2.H`, `DSP.H`, and `GEN.H`, with platform-neutral opaque window/instance handles and native calling-convention macros. The case-sensitive `IN2.H` include is fixed.
- A POSIX module loader using `dlopen`/`dlsym`/`dlclose`, plus compiled fixture tests that load native input and output modules and exercise the original callback contracts.
- A native test executable covering Hann and Kaiser coefficient checks, window multiplication and invalid-parameter checks, 8/16/24/32-bit PCM conversion and round-trip checks, signed/unsigned 8-bit expansion, gain saturation, F32 IIR impulse response and reset, F64 identity response and reset, streaming stereo ReplayGain analysis, result validity, and rejection of unsupported sample rates. A C11 header smoke test checks the published plugin ABI constants and field ordering. Dynamic-module tests validate input and output descriptors, their versions and function tables, input recognition/play/pause/seek/metadata/stop, output open/write/pause/flush/close, symbol lookup, and loader failure paths.

The portable window backend follows Intel IPP's Hann and Kaiser equations; its 8-point reference values are checked in the test suite.

The portable IIR backend follows the original IPP tap layout: numerator taps B0..Bn followed by denominator taps A0..An. The IPP-dependent Windows implementation remains in `Src/nsutil/iir.cpp` for the existing Windows build.

## Build on Linux or macOS

From the repository root:

```sh
cmake -S port/native-desktop -B build/native-desktop -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native-desktop --parallel
ctest --test-dir build/native-desktop --output-on-failure
```

The install target includes the ReplayGain, PCM, IIR, and window APIs plus the minimal Wasabi export header they require.

Install to a user prefix:

```sh
cmake --install build/native-desktop --prefix "$HOME/.local"
```

Requirements: CMake 3.21+, Ninja, and a C/C++ compiler. This component has no Qt, FFmpeg, Intel IPP, x86 intrinsics, or platform GUI dependency.

## Scope boundary

The input/output ABI tests are bridges for newly compiled native modules; they do not make existing Windows `.dll` plugins loadable on Linux/macOS. The current loader supports `.so` and `.dylib` modules only. Original Windows input/output plugins still need their platform-specific dependencies replaced or wrapped.

This is a real original Winamp module moved onto a native build path, not a finished player. The Winamp application entry point still has extensive Win32 windowing, COM, DirectX, WinMM, registry, and resource dependencies. Those are not hidden behind Wine or replaced by the Linamp prototype. The Wasabi/Maki skin runtime and the player host still need to be integrated into the native application architecture.