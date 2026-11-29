# ISO GrowingPlayer

A replay player for recordings that are **still being written**. It watches the folder of
[ISO Recorder](https://github.com/studiokrause/iso-recorder), plays every file a few seconds behind the recording,
lets you mark highlights into a playlist and sends both players to **NDI** — the way a replay server is operated.

![ISO GrowingPlayer](docs/screenshot.png)

*The list shows every state of a file: waiting for buffer, growing, no new data, unreadable and finished. The match
pictures are generated images, not a real event.*

## Features

- **Sources**: a folder (subfolders optional) and any **single video files added from disk** — **Add files…** above the
  list or drag and drop onto the window; right-click an added file to remove it from the list.
- **File list**: channel name, recording start time, the **playable length
  updated live**, and — while there is not enough material yet — how much buffer there is (`Waiting for buffer: 0.8 of 2.0 s`).
  Files without new data are marked as paused or stopped.
- **Thumbnails** in the list, taken from the middle of each file; for a recording in progress they follow its growth.
  Hover over a badge (P, PL, GROWING, NO DATA …) for its meaning.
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

## Supported files

| Container | Video | Audio |
|---|---|---|
| MP4 / MOV recorded as *growing file* (or any finished MP4 / MOV) | H.264, H.265, AV1, ProRes | AAC |
| MKV | H.264, H.265, AV1, ProRes | AAC |
| MPEG-TS | H.264, H.265 | AAC |

An ordinary (non-growing) MP4 / MOV cannot be read until the recording is closed — the list says so.
**In ISO Recorder use MKV or TS, or MP4 / MOV with the *growing file* option.**

The `.json` description file written by ISO Recorder next to each recording gives the channel name, the exact start time,
pauses and the order of split parts. Without it the player still works and takes the start time from the file name or the file.

## Requirements

- Windows 10 (1903 or newer) or Windows 11, 64-bit.
- [NDI Runtime](https://ndi.video/tools/) (installed with NDI Tools) for the NDI outputs. Everything else is included.
- Video is decoded on the processor. Two 1080p50 H.264 players with both NDI outputs used about 2 of 6 cores on an
  Intel i5-8400T while ISO Recorder was recording on the same computer.

## Install

Download from [Releases](https://github.com/studiokrause/iso-growingplayer/releases):

- `IsoGrowingPlayer-<version>-setup.exe` — installer (no administrator rights needed), or
- `IsoGrowingPlayer-<version>-win64.zip` — portable: unpack anywhere and run `IsoGrowingPlayer.exe`.

For a Stream Deck also take `isogrowingplayer-<version>.0.tgz` — the Bitfocus Companion module (Companion → **Modules** →
**Import module package**). It is also in the program folder, `companion\`.

## Quick start

1. Click **Open…** and choose the folder with the recordings.
2. Double-click a recording. It starts playing at once: a growing one at its live end, a finished one from the first
   frame. Untick **Auto play after double click** under the list to only open it.
3. Watch, scrub, change speed. Press **5 s** (or `4`) to mark the last five seconds, or set **A** and **B** and press
   **ADD TO PLAYLIST**.
4. Switch on **NDI** in the title bar of each player and press **PLAY** in the playlist player.

### The live buffer

A recording becomes readable in small steps (about one second for MP4 / MOV fragments). Playback of a growing file stays
behind its end by the **live buffer** (2 s by default, Settings). When the player reaches the end of the available
material it shows **WAITING FOR BUFFER** with the amount collected, and continues by itself. If the recording is paused
or stopped, the player plays to the last frame and waits there. Playing faster than 100% drops back to 100% when it
catches up with the recording.

### Behaviour worth knowing

- **Speed**: 0–200%, forward only; no frame interpolation in slow motion.
- **Playlist speed**: until you change it, every marker plays at its own speed. After you change it (slider, buttons, keys,
  OSC, MIDI, Stream Deck), the following markers keep that speed — switch **Keep the last set speed** off in Settings to
  always use the speed of the marker. 0% (still picture) is not remembered; a new or loaded playlist starts afresh.
- **Sound** plays at 100% only. Settings can enable sound between 50% and 200% (the pitch changes).
- **"Last N seconds"** end at the playhead (default) or at the live end (`FROM LIVE`). A marker never crosses into the
  previous part of a split recording.
- **New markers** have 100% speed; change it per marker (right-click, or **EDIT…**). The playlist speed slider changes the
  current playback only.
- **Double-click** a marker to play it in the playlist player. Untick **Auto play after double click** under the
  playlist to only cue it. The file list and the playlist have their own option; both are on by default and remembered.
- **Split recordings**: the player continues with the next part by itself; **LIVE** jumps to the newest part.
- **NDI format** follows the file. When it changes, the NDI source restarts under the same name (receivers reconnect).
  Choose a fixed resolution and frame rate in Settings if your recordings differ — recommended on air.
- NDI outputs send a continuous stream: the still frame and silence while paused.

## Keyboard shortcuts

Every shortcut can be changed: ☰ menu → **Keyboard shortcuts…** (a section of Settings). Select an action, click the
field and press the new key; **Remove shortcut** and **Reset all to default** are next to it. A key runs one action only
— assigning it takes it away from the previous one. Actions without a default key (play, pause, NDI, monitoring,
previous / next file and more) can be given one there. The defaults:

| Keys | Action |
|---|---|
| `Space` | Player: play / pause |
| `←` `→` | One frame back / forward (`Shift`: 1 s, `Ctrl`: 5 s) |
| `Home` `End` | Start / end of the file |
| `L` | Go to the live end |
| `-` `+` | Speed −5% / +5% |
| `0` `8` `9` `Backspace` | Speed 0% / 25% / 50% / 100% |
| `I` `O` `X` | Set A / set B / clear |
| `P` `R` | Play A–B / repeat A–B |
| `M` or `Insert` | Add A–B to the playlist |
| `1` … `7` | Mark the last 1, 2, 3, 5, 10, 15, 30 s |
| `F1` … `F4` | Mark the last C1 … C4 seconds |
| `Enter` `.` | Playlist: play / pause, stop |
| `Page Up` `Page Down` | Playlist: previous / next marker |
| `Delete` | Remove the selected marker |
| `Ctrl+8` `Ctrl+9` `Ctrl+Backspace` | Playlist speed 25% / 50% / 100% |
| `Ctrl+O` | Add files to the list |

## Remote control

☰ menu → **Remote control (OSC, MIDI)…** (a section of Settings): OSC over UDP (default port **8100**, so it can run next
to ISO Recorder on 8000) and MIDI (buttons, faders for speed and position, button lights, MIDI learn). Off until you
switch it on; OSC has no password. A Stream Deck is controlled through the Companion module, which uses OSC.
All paths, feedback messages and default MIDI notes: [docs/Remote-Control.md](docs/Remote-Control.md).

## Playlist files

The current playlist is saved automatically. **SAVE…** writes a `*.isoplaylist.json` file:

```json
{
  "schema": "isogp.playlist",
  "version": 1,
  "clips": [
    { "name": "M001", "file": "Match_01_CAM_1_001.mp4", "inMs": 15080, "outMs": 25080, "speed": 1.0,
      "channel": "CAM 1", "start": "2026-11-28T16:18:32.000" }
  ]
}
```

Files lying in the playlist's folder (or below it) are stored with relative paths, so the folder can be moved as a whole.

## Limitations of version 0.3

- No reverse playback, no export of markers to video files.
- The Companion module was tested with its own code against the running player; **not** inside an installed Companion or
  on a physical Stream Deck. There is no separate Elgato Stream Deck plugin.
- MIDI was tested with injected messages and by opening a real controller; physical buttons and lights were not tried.
- One player does not switch camera angles at the same time of day; open the other channel's file instead.
- Pauses made during a recording are added to the time of day only after ISO Recorder writes them to the description file
  (at the next split or at the end of the recording).
- Tested with files from ISO Recorder 3.5 and FFmpeg. Not tested: files read over a network share, 4K, and reception in a
  hardware or software vision mixer (NDI was verified with an NDI receiver on the same computer).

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

ISO GrowingPlayer is released under the [MIT License](LICENSE). The bundled libraries keep their own licences, listed
below.

## Third-party components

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

## Authors

Studio Krause + Claude
