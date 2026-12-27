# Native desktop port: Linux + macOS

## Product target

Port the original Winamp desktop application to native Linux and macOS. This is
not a Qt player that imitates Winamp and not a feature-limited classic-skin clone.
The original source tree is the behavioral and implementation baseline. Preserve
the original application, Wasabi/Tataki services, skin formats and semantics,
playlist/library, playback graph, DSP, visualization, preferences, and plug-in
architecture wherever possible.

Both platforms are first-class targets:
- Linux: x86_64 and aarch64 where dependencies permit; native desktop/audio
  integration (Wayland and X11 where supported, PipeWire/PulseAudio/ALSA as
  appropriate).
- macOS: Apple Silicon and Intel where practical; native Cocoa/windowing,
  CoreAudio, filesystem, IPC, packaging, signing/notarization considerations.

No Wine/Proton, no external-player runtime dependency, and no Windows-only
launcher path. Do not replace the original UX with generic Qt widgets.

## Existing repository facts

The original Visual Studio solution is a multi-project application. It includes
winampv6 plus Wasabi, Tataki, playlist, metadata/media utilities, input/output
and general plug-ins. The main project is tightly coupled to Win32, DirectX 9,
Win32 resources, Windows multimedia APIs, and Windows system libraries.

The current qt/ directory is a separate, basic Linux prototype with its own
playback engine and Qt Widgets UI. Its CMake configuration explicitly rejects
non-Linux platforms. It is useful as a temporary reference for Linux audio
experiments, but it is not the architecture or implementation of the port. Do not
mistake making that prototype compile on macOS for porting Winamp.

## Non-negotiable preservation goals

- Original classic skin engine and behavior, including .wsz archives and
  independent Main, Equalizer, and Playlist windows.
- Original modern skin system and Maki execution wherever source and licensing
  allow; no static-only XML approximation as a substitute.
- Original window interaction: drag, shade mode, docking/snapping, z-order,
  transparency/regions where the platform supports them, keyboard shortcuts,
  context menus, and persisted layout.
- Original playlist, media library, metadata, preferences, playback graph,
  input/DSP/output/general plugin contracts, visualization, ReplayGain,
  crossfade, streaming, and supported media formats.
- Native platform services and packaging for both Linux and macOS.
- Compatibility tests using real skins, presets, playlists, plugin fixtures,
  and media samples.

## Architecture

Keep portable application logic and platform services separate. Introduce narrow
platform interfaces for:
- windows, surfaces, drawing/compositing and input;
- audio device enumeration, output streams, timing and device changes;
- filesystem paths, settings, file associations and drag/drop;
- IPC, single-instance behavior, global shortcuts and desktop integration;
- dynamic library loading, plugin discovery, lifecycle and isolation;
- networking, timers, threads, synchronization and system notifications.

Implement Linux and macOS backends behind those interfaces. Prefer native APIs:
Linux desktop/window and audio facilities; Cocoa/AppKit and CoreAudio on macOS.
A cross-platform library may be used where it genuinely preserves Winamp's
semantics and reduces platform-specific code, but must not flatten the original
windowing/skin experience.

## Build and dependency strategy

Replace the Visual Studio-only solution with a reproducible CMake-based native
build graph (or another cross-platform build system only if justified). Support
GCC/Clang on Linux and Apple Clang on macOS. Remove assumptions about MSVC,
Windows SDK, DirectX, Win32 resources, registry, COM, WinMM/ACM, and Windows DLL
loading from shared code; isolate unavoidable compatibility shims in platform
backends.

Audit all vendored and external dependencies, versions, architectures, licenses,
and platform support. Do not silently fetch obsolete binary SDKs or assume that
Windows-only dependencies have portable equivalents. Prefer maintained system
libraries or pinned source dependencies with reproducible builds.

The Qt prototype may remain buildable independently during migration, but it is
not the deliverable and must not dictate the port's architecture.

## Licensing and provenance gate

The historical Winamp source release has had restrictive licensing and
third-party provenance concerns. Before distributing binaries, source changes,
or a public derivative, verify the exact license text attached to this checkout
and the rights for every bundled dependency/resource. Do not assume that source
visibility grants redistribution rights. Keep provenance and license records
with the port; isolate components whose terms do not permit the intended use.
This is an engineering constraint, not a reason to silently substitute a clone.

## Completion criteria

The port is not complete merely because a binary launches or audio plays. A
release candidate must build and run natively on Linux and macOS and pass:
- original classic skin loading/rendering and interaction;
- original modern skin loading and script behavior to the supported compatibility
  target;
- playlist/library/metadata/preferences persistence;
- audio output, seeking, gapless transitions, DSP/EQ, ReplayGain and visualization;
- plugin loading and lifecycle for the supported native plugin ABI;
- platform-specific input, device changes, file associations, drag/drop and IPC;
- clean install/uninstall and packaging on both operating systems.

Publish a precise compatibility matrix. Unsupported Windows-only plugins must be
identified as such; do not imply that an arbitrary Windows plugin binary can run
natively on Linux/macOS.

## Engineering execution

Work toward the complete port, not a sequence of cosmetic prototypes. Make
coherent subsystem changes, integrate them, and run native builds/tests on both
platforms. Keep the known-good linamp prototype intact as a fallback/reference.
Do not claim completion until the criteria above are verified on actual Linux and
macOS environments.
