# Linamp Qt client

Linamp is a native Linux desktop audio player implemented with Qt 6 Widgets. The active player is built for Linux; Windows and macOS packaging are intentionally out of scope.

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

Requirements: CMake 3.21+, a C++17 compiler, Qt 6.4+ with the Widgets, Multimedia and Test modules, FFmpeg development libraries (`libavformat`, `libavcodec`, `libavutil` and `libswresample`) and `pkg-config`.

For Arch Linux, the required development and runtime packages are available from the official repositories:

```sh
sudo pacman -S --needed base-devel cmake ninja pkgconf qt6-base qt6-multimedia qt6-multimedia-ffmpeg ffmpeg
```

Configure, compile, run the tests and install into the user's local prefix:

```sh
cmake -S qt -B build/qt -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build/qt --parallel
ctest --test-dir build/qt --output-on-failure
cmake --install build/qt
```

The install target places the executable in `~/.local/bin` and the desktop entry in `~/.local/share/applications`. Make sure `~/.local/bin` is on `PATH`. Files, folders and HTTP(S) streams can be opened directly: `linamp /path/to/music https://example.org/stream.mp3`.


## Not implemented yet

Classic Winamp input/output plug-ins, third-party DSP plug-in hosting, Winamp skins, the original Winamp playback graph, persistent library database/indexing/file watching, ReplayGain/crossfade and advanced metadata editing still need explicit implementation. The current folder list only performs recursive folder-to-playlist scans; it is not a full media-library database.
