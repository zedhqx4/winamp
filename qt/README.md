# Linamp Qt client

The Qt client is the new desktop application entry point for the `linamp` branch. It is isolated from the legacy Win32 solution so the new application can be built and exercised without the original Visual Studio toolchain.

## Implemented

- Native Qt Widgets application.
- Playback control behind a replaceable `PlaybackBackend` interface.
- FFmpeg demuxing, decoding and sample-rate/channel/sample-format conversion to PCM.
- Qt `QAudioSink` output using the host system audio device.
- Add individual audio files or recursively scan a folder.
- Drag and drop local files, folders and HTTP(S) stream URLs.
- Open a stream directly by URL or pass files, folders and streams on the command line.
- Playlist selection, double-click playback and text filtering.
- M3U playlist import/export, including relative local paths and HTTP(S) stream entries with `EXTINF` names.
- Remove, reorder and clear playlist tracks.
- Play, pause, stop, previous, next, seek and volume.
- Ten-band graphic equalizer (31 Hz to 16 kHz), preamp and live adjustment.
- Optional 32-band logarithmic spectrum visualizer, computed from post-EQ PCM.
- Equalizer settings persisted between sessions.
- Preferences dialog with General, Audio, Playback, Library, Interface, Keyboard and Components pages.
- Playback preference to start automatically when adding the first track to an empty playlist.
- Managed library-folder list with optional recursive add-to-playlist on startup and a manual scan action.
- Selectable system audio output device and configurable output buffer (50–1000 ms); changes preserve playback position.
- Main menus for File, Edit, Playback, View and Help, plus playlist context actions.
- Editable keyboard shortcuts with persistent settings, live application and duplicate-combination prevention.
- Shuffle and repeat off / all / one.
- Track metadata: title, artist, album, album artist, genre, date, track/disc numbers, codec, container, bitrate, sample rate, channels and bit depth.
- Track title falls back to the playlist name or file name; resolved titles are retained when saving M3U.
- Playback error reporting.
- Automatic session restore: playlist, volume, shuffle and repeat mode.
- Unit tests for local/remote playlist handling, navigation, repeat modes, removal, reordering, metadata, volume, equalizer bypass/boost/clamping, FFT tone detection, WAV decoding, PCM resampling, decoder seeking and Preferences UI behavior.
- CI smoke-launches the desktop window with Qt's offscreen platform plugin.
- Keyboard shortcuts: Space (play/pause), N (next), P (previous), Delete (remove selected), Alt+Up/Down (reorder).

The UI and playlist logic do not depend on Qt Multimedia. A future decoder/output implementation can implement `PlaybackBackend` without rewriting the window or playlist behavior. The active playback path is FFmpeg → PCM ring buffer → Qt `QAudioSink`. Qt supplies the platform audio-device integration; it does not decode the media. This keeps the decoder and playback control path independent from the desktop widgets.

## Build

Requirements: CMake 3.21+, a C++17 compiler, Qt 6.4+ with the Widgets, Multimedia and Test modules, and FFmpeg development libraries (libavformat, libavcodec, libavutil and libswresample). `pkg-config` is optional when FFmpeg is available through standard CMake search paths or `FFMPEG_ROOT`.

```sh
cmake -S qt -B build/qt -DCMAKE_BUILD_TYPE=Release
cmake --build build/qt --parallel
ctest --test-dir build/qt --output-on-failure
cmake --install build/qt --prefix ~/.local
```

On Arch Linux, install `cmake`, `pkgconf`, `ffmpeg`, `qt6-base` and `qt6-multimedia`. The install target also installs a Linux desktop entry and audio/M3U MIME associations. Files, folders and HTTP(S) streams can also be opened directly: `linamp /path/to/music https://example.org/stream.mp3`.

### Runtime dependencies and portable Windows packages

FFmpeg is linked as libraries; the FFmpeg command-line program is not invoked. Its headers and import libraries are build-time dependencies. A Windows portable build can place the required FFmpeg runtime DLLs beside `linamp.exe`, so end users do not have to install FFmpeg separately:

```powershell
cmake -S qt -B build/qt -DFFMPEG_ROOT=C:/sdk/ffmpeg -DLINAMP_FFMPEG_RUNTIME_DIR=C:/sdk/ffmpeg/bin -DLINAMP_REQUIRE_BUNDLED_FFMPEG=ON
cmake --build build/qt --config Release
cmake --install build/qt --config Release --prefix dist/linamp
windeployqt dist/linamp/bin/linamp.exe
```

`LINAMP_FFMPEG_RUNTIME_DIR` stages FFmpeg DLLs in the application directory. `windeployqt` stages the Qt runtime and platform plugins. The runtime directory must contain the complete DLL dependency set for the FFmpeg build being used, and the package must include the matching FFmpeg license/notices. This keeps FFmpeg out of the source repository while allowing the player to ship as a self-contained Windows application. Linux distro packages may depend on system FFmpeg libraries; portable Linux packaging still needs its own runtime staging step.

## Not implemented yet

Classic Winamp input/output plug-ins, third-party DSP plug-in hosting, Winamp skins, the original Winamp playback graph, persistent library database/indexing/file watching, ReplayGain/crossfade and advanced metadata editing still need explicit implementation or cross-platform ports. The current folder list only performs recursive folder-to-playlist scans; it is not a full media-library database.
