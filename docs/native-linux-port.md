# Native Linux port of the original Winamp

## Direction

This branch is a port of the original Winamp desktop application, not a Qt recreation.
The existing `qt/` client remains available as a working prototype and reference for
Linux audio-device experiments, but it is not the product architecture or the source
of the Winamp user experience.

The original `Src/` tree is the source of truth for application behavior, UI,
configuration, media library, playlist, skins, visualization, and plug-in contracts.
Preserve and port those systems instead of replacing them with new approximations.

## What the source tree tells us

The checked-in Visual Studio solution is a multi-project application, not a single
player source file. It includes the `winampv6` application and a large dependency
graph: Wasabi, Tataki, playlist, media/metadata utilities, input plug-ins, output
plug-ins, DSP/visualization-related components, and general plug-ins. The main
`winampv6` project is explicitly tied to Win32, DirectX 9, Win32 resources,
Windows multimedia APIs, and Windows system libraries. A Linux port therefore
needs a platform layer and a native build graph; changing the window toolkit alone
would discard much of the original application.

## Porting principles

1. Keep the original Winamp application and Wasabi/Tataki code as the behavioral
   reference and porting substrate.
2. Keep the original skin system and its rendering/layout semantics. Classic
   `.wsz` skins and modern skin support must be tested against real skin archives.
3. Preserve the original plug-in model where technically possible. Define a Linux
   ABI/loader strategy rather than silently replacing plug-ins with hard-coded
   features.
4. Replace Windows OS services behind narrow platform interfaces: windowing,
   input, audio output, filesystem/path handling, IPC, timers, networking, and
   system integration.
5. Prefer native Linux APIs and libraries. Do not introduce Wine/Proton or require
   another media player as a runtime dependency.
6. Keep the current Qt prototype buildable while the native port is developed, but
   do not expand its bespoke UI as a substitute for porting Winamp.
7. Do not claim compatibility until it is exercised with original skins, playlists,
   plug-ins, and representative media.

## Milestones

### P0 — Source and dependency audit

- Map the `winampv6` entry point and its complete project dependency graph.
- Classify source files as portable, Windows-wrapper candidates, or deeply
  Windows-specific.
- Identify all Win32/COM/DirectX/WinMM/ACM dependencies and their call sites.
- Inventory Wasabi windowing, skin loading/rendering, input routing, and plug-in
  registration interfaces.
- Audit bundled and external dependencies, licenses, and build requirements.

### P1 — Native build foundation

- Add a Linux-native build system for the original source components, starting
  with portable libraries and their existing tests.
- Introduce explicit platform interfaces and Linux implementations; avoid broad
  compatibility-header hacks that disguise Win32 assumptions.
- Establish a repeatable Arch Linux build and CI checks before attempting the
  complete desktop executable.

### P2 — Original desktop shell

- Bring up the original application shell with native Linux windowing and input.
- Restore classic skin rendering and independent Main, Equalizer, and Playlist
  windows using original skin assets and behavior.
- Verify drag, docking/snapping, shade mode, transparency/regions where supported,
  keyboard shortcuts, context menus, and saved layout.

### P3 — Playback and plug-ins

- Port the original playback graph and plug-in manager.
- Implement native Linux output and system integration while retaining the
  original input/DSP/general plug-in contracts where feasible.
- Validate plug-in discovery, loading, lifecycle, configuration, and failure
  isolation.

### P4 — Full experience

- Port media library, metadata editing, playlists, visualization, ReplayGain,
  crossfade, CD/network features where applicable, preferences, and remaining
  desktop integrations.
- Build a compatibility suite from original skins, playlists, presets, and
  plug-ins, documenting unsupported Windows-only extensions precisely.

## First engineering gate

Do not start by rewriting the UI. First produce a dependency/call-site map from
`winampv6` down through Wasabi/Tataki and the platform-specific services. Then
select the smallest genuinely portable original components, compile them natively,
and grow the Linux platform layer from those verified boundaries.

The goal is the original Winamp experience running natively on Linux, not merely
an audio player with similar controls.
