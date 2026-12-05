# <img src="docs/icon.png" width="48" align="top" alt=""> ISO GrowingPlayer

![ISO GrowingPlayer](docs/splash.png)

**ISO GrowingPlayer is a replay player for recordings that are still being written, for Windows.** It watches the folder
of [ISO Recorder](https://github.com/studiokrause/iso-recorder), plays every file a few seconds behind the recording, lets
you mark highlights into a playlist and sends both players to **NDI** — the way a replay server is operated.

![ISO GrowingPlayer — file list, player and playlist player during a match](docs/screenshot.png)

*The list shows every state of a file: waiting for buffer, growing, no new data, unreadable and finished. The match
pictures are generated images, not a real event.*

- **[Download — latest release](https://github.com/studiokrause/iso-growingplayer/releases/latest)**
- **[Documentation — user guide](docs/User-Guide.md)**
  - [Quick start](docs/User-Guide.md#quick-start)
  - [The window](docs/User-Guide.md#the-window) · [Recordings](docs/User-Guide.md#recordings) · [Player and markers](docs/User-Guide.md#player-and-markers)
  - [Playlist](docs/User-Guide.md#playlist) · [Outputs and sound](docs/User-Guide.md#outputs-and-sound)
  - **Control:**
    - **[Keyboard](docs/User-Guide.md#keyboard)**
    - **[OSC](docs/Remote-Control.md#osc)**
    - **[Bitfocus Companion / Stream Deck](docs/Remote-Control.md#stream-deck-bitfocus-companion)**
    - **[MIDI](docs/Remote-Control.md#midi)**

[MIT License](LICENSE) · [Changelog / version history](CHANGELOG.md)

[Source code and building](#building-from-source)

## Contents

- [Features](#features)
- [Companion software: ISO Recorder](#companion-software-iso-recorder)
- [Requirements](#requirements)
- [Installation](#installation)
- [Testing and limitations](#testing-and-limitations)
- [License](#license)
- [Project documents](#project-documents)
- [Building from source](#building-from-source)
- [Authors](#authors)

## Features

- **Sources**: a folder (subfolders optional) and any **single video files added from disk** — **Add files…** above the
  list or drag and drop onto the window; right-click an added file to remove it from the list.
- **File list**: channel name, recording start time, the **playable length
  updated live**, and — while there is not enough material yet — how much buffer there is (`Waiting for buffer: 0.8 of 2.0 s`).
  Files without new data are marked as paused or stopped.
- **Thumbnails** in the list, taken from the middle of each file; for a recording in progress they follow its growth.
  Hover over a badge (P, PL, GROWING, NO DATA …) for its meaning.
- **Recorder markers**: markers set in ISO Recorder (3.9 and newer) appear on the timeline; jump between them (`[`, `]`)
  and add one to the playlist (`K`), from the window, the keyboard, OSC, MIDI or Companion.
- **Player**: play / pause, frame and second steps, timeline with scrubbing and mouse-wheel zoom, **LIVE** button,
  speed slider from **0% (still) to 200%** with presets, time of day of the current frame.
- **A/B points**, repeat A–B, add A–B to the playlist.
- **Mark the last** 1, 2, 3, 5, 10, 15 or 30 seconds, or four **custom lengths** (right-click a button to change it),
  counted back from the playhead or from the live end of the recording.
- **Playlist player** (independent second player): cue, play, previous / next, automatic cut to the next marker,
  loop, speed per marker and live speed override, drag to reorder, edit in / out / speed, save and load.
  The speed you set on the playlist player **is kept for the following markers** (Settings, on by default).
- **Outputs**: a view in the window for each player, **two separate NDI sources** (`ISO GrowingPlayer` and
  `ISO GrowingPlayer Playlist`, names configurable), and sound monitoring of one player on a local audio device.
- **Editable keyboard shortcuts** (Settings → Keyboard shortcuts), shown in the tooltips of the buttons, see below.
- **Stream Deck**: a **Bitfocus Companion module** (second download of every release) with ready-made button presets.
- **Remote control by OSC and MIDI** with status feedback, button lights and MIDI learn — see
  [docs/Remote-Control.md](docs/Remote-Control.md).
- Reads files **read-only** and shares them fully: the recorder can keep writing, close, rename or delete them.
- Interface in English, Polski, Deutsch, Español, Italiano, Français.

## Companion software: ISO Recorder

[ISO Recorder](https://github.com/studiokrause/iso-recorder) is the multichannel recorder this player is made for. It
writes the files and the `.json` description next to each of them (channel name, exact start time, pauses, split parts).
**Record to MKV or TS, or to MP4 / MOV with the *growing file* option** — an ordinary MP4 / MOV cannot be read until the
recording is closed. Both programs can run on one computer.

## Requirements

- Windows 10 (1903 or newer) or Windows 11, 64-bit.
- [NDI Runtime](https://ndi.video/tools/) (installed with NDI Tools) for the NDI outputs. Everything else is included.
- Video is decoded on the processor. Two 1080p50 H.264 players with both NDI outputs used about 2 of 6 cores on an
  Intel i5-8400T while ISO Recorder was recording on the same computer.

## Installation

Download from [Releases](https://github.com/studiokrause/iso-growingplayer/releases):

- `IsoGrowingPlayer-<version>-setup.exe` — installer (no administrator rights needed), or
- `IsoGrowingPlayer-<version>-win64.zip` — portable: unpack anywhere and run `IsoGrowingPlayer.exe`.

For a Stream Deck also take `isogrowingplayer-<version>.0.tgz` — the Bitfocus Companion module (Companion → **Modules** →
**Import module package**). It is also in the program folder, `companion\`.

Then follow the [quick start](docs/User-Guide.md#quick-start).

## Testing and limitations

- No reverse playback, no export of markers to video files.
- The Companion module was tested with its own code against the running player; **not** inside an installed Companion or
  on a physical Stream Deck. There is no separate Elgato Stream Deck plugin.
- MIDI was tested with injected messages and by opening a real controller; physical buttons and lights were not tried.
- One player does not switch camera angles at the same time of day; open the other channel's file instead.
- Pauses made during a recording are added to the time of day only after ISO Recorder writes them to the description file
  (at the next split or at the end of the recording).
- Tested with files from ISO Recorder 3.5 and FFmpeg. Not tested: files read over a network share, 4K, and reception in a
  hardware or software vision mixer (NDI was verified with an NDI receiver on the same computer).

Tests (PowerShell, need `ffmpeg` / `ffprobe` in `PATH` and a built ISO Recorder as the source of growing files):

| Script | Checks |
|---|---|
| `tests\verify_test.ps1 -Files …` | every frame and random access against FFmpeg |
| `tests\growing_test.ps1` | frames read while the file grows, all containers and codecs |
| `tests\live_test.ps1` | list, buffering, recording pause, markers and playlist on growing files |
| `tests\app_test.ps1` | every control, shortcut and playlist function |
| `tests\ui_test.ps1` | thumbnails, shortcuts, tooltips, kept playlist speed, single files added from disk |
| `tests\companion_test.ps1` | Companion module: unit tests and control of the running player |
| `tests\robust_test.ps1` | unreadable and damaged files, killed recorder, deleted file |
| `tests\remote_test.ps1` | OSC with real UDP packets, feedback, settings, MIDI mapping and learn |
| `tests\ndi_test.ps1` | both NDI outputs: picture, sound, continuity across cuts |
| `tests\perf_test.ps1` | 1080p50 while recording, change of output format |

## License

ISO GrowingPlayer is released under the [MIT License](LICENSE). The bundled libraries keep their own licences.

### Third-party components

The Windows packages contain unmodified libraries as separate DLL files, which you may replace with your own builds:

| Component | Licence |
|---|---|
| [Qt](https://www.qt.io/) 6.10.3 | LGPL 3.0 |
| [GStreamer](https://gstreamer.freedesktop.org/) 1.28.8 and its plugins | LGPL 2.0 / 2.1 or later (some plugins MPL 2.0, MIT or BSD) |
| [FFmpeg](https://ffmpeg.org/) 7.1 libraries | LGPL 2.1 or later, built without GPL and non-free parts |
| [dav1d](https://code.videolan.org/videolan/dav1d) | BSD 2-Clause |

Source code links and the list of the other libraries are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). The full
licence texts are in the `licenses` folder of the installed program and of the ZIP. GPL plugins are not included, and
neither is the NDI runtime.

NDI® is a registered trademark of Vizrt NDI AB.

## Project documents

- [User guide](docs/User-Guide.md)
- [Remote control — OSC, MIDI, Stream Deck](docs/Remote-Control.md)
- [Changelog](CHANGELOG.md)
- [Third-party notices](THIRD-PARTY-NOTICES.md)
- [AGENTS.md](AGENTS.md) — project state and working rules (in Polish)

## Building from source

Visual Studio Build Tools (C++, CMake, Ninja), Qt 6 (MSVC x64) in `C:\Qt`, GStreamer MSVC x64 with the development files
(it also provides FFmpeg and dav1d), and Inno Setup 6 for the installer.

```powershell
scripts\build.ps1        # build\IsoGrowingPlayer.exe
scripts\package.ps1      # dist\IsoGrowingPlayer\ and the portable ZIP
scripts\installer.ps1    # dist\IsoGrowingPlayer-<version>-setup.exe
```

The splash screen `res\splash.png` is composed by `python scripts\make_splash.py` (Pillow, numpy) from the artwork in
`art\`, the screenshot `docs\screenshot.png` and the version number in `CMakeLists.txt` — run it after changing the version.

The Companion module in `companion\isogrowingplayer` needs Node.js (22.20+ or 26); `scripts\package.ps1` builds it
(`npm ci` once to fetch its libraries).

## Authors

Studio Krause + Claude
