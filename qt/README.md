# Linamp Qt client

This is the first native Qt 6 desktop client in the `linamp` branch. It is isolated from the legacy Win32 solution so the new desktop application can be built and exercised without the original Visual Studio toolchain.

## Implemented

- Native Qt Widgets application.
- Audio playback through Qt Multimedia (`QMediaPlayer` + `QAudioOutput`).
- Add individual audio files or recursively scan a folder.
- Drag and drop local files and folders.
- Playlist selection and double-click playback.
- M3U playlist import/export, with relative paths on save.
- Remove the selected track and clear the playlist.
- Play, pause, stop, previous, next, seek and volume.
- Shuffle and repeat off / all / one.
- Track title from media metadata, falling back to the file name.
- Playback error reporting.
- Keyboard shortcuts: Space (play/pause), N (next), P (previous), Delete (remove selected).

The Qt Multimedia backend is selected by Qt for the host platform. The UI does not call Win32, Cocoa, WASAPI, CoreAudio, ALSA or PipeWire APIs directly. This is an intentional seam: a dedicated playback backend can replace the current Qt Multimedia adapter without rewriting the UI.

## Build

Requirements: CMake 3.21+, a C++17 compiler, and Qt 6.5+ with the Widgets and Multimedia modules.

```sh
cmake -S qt -B build/qt -DCMAKE_BUILD_TYPE=Release
cmake --build build/qt --parallel
```

On Arch Linux, the relevant system packages are `cmake`, `qt6-base` and `qt6-multimedia`.

## Important boundaries

This client does not yet load classic Winamp input/DSP/output plugins, read Winamp skins, or reuse the legacy Winamp playback graph. Those interfaces are Windows/Wasabi-coupled and must be ported behind explicit cross-platform interfaces. Qt Multimedia is the bootstrap playback backend, not a claim that the original Winamp engine has already been ported.
