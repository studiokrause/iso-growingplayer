# ISO GrowingPlayer — User guide

Version 0.5. [Back to the README](../README.md) · [Remote control](Remote-Control.md)

## Contents

- [Quick start](#quick-start)
- [The window](#the-window)
- [Recordings](#recordings)
- [Player and markers](#player-and-markers)
- [Playlist](#playlist)
- [Outputs and sound](#outputs-and-sound)
- [Keyboard](#keyboard)
- [Remote control](#remote-control)

## Quick start

1. Click **Open…** and choose the folder with the recordings.
2. Double-click a recording. It starts playing at once: a growing one at its live end, a finished one from the first
   frame. Untick **Auto play after double click** under the list to only open it.
3. Watch, scrub, change speed. Press **5 s** (or `4`) to mark the last five seconds, or set **A** and **B** and press
   **ADD TO PLAYLIST**.
4. Switch on **NDI** in the title bar of each player and press **PLAY** in the playlist player.

## The window

![The window of ISO GrowingPlayer](screenshot.png)

- **Top bar**: source folder, position of the player, time of day of the current frame, distance to the live end,
  remaining time of the playlist, and the ☰ menu (folder, files, playlist, language, Settings).
- **Left**: the list of recordings. **Middle**: the player with its timeline, transport, speed, A/B and marker buttons.
  **Right**: the playlist player and the list of markers.
- Hover over a button to see its keyboard shortcut, and over a badge in the list to see its meaning.
- The interface is available in English, Polski, Deutsch, Español, Italiano and Français.

## Recordings

The list shows a folder (subfolders optional) and any single video files added with **Add files…** or dropped onto the
window; right-click an added file to remove it from the list. Files are opened **read-only** and shared fully, so the
recorder can keep writing, close, rename or delete them.

### Supported files

| Container | Video | Audio |
|---|---|---|
| MP4 / MOV recorded as *growing file* (or any finished MP4 / MOV) | H.264, H.265, AV1, ProRes | AAC |
| MKV | H.264, H.265, AV1, ProRes | AAC |
| MPEG-TS | H.264, H.265 | AAC |

An ordinary (non-growing) MP4 / MOV cannot be read until the recording is closed — the list says so.
**In ISO Recorder use MKV or TS, or MP4 / MOV with the *growing file* option.**

The `.json` description file written by ISO Recorder next to each recording gives the channel name, the exact start time,
pauses and the order of split parts. Without it the player still works and takes the start time from the file name or the file.

### The live buffer

A recording becomes readable in small steps (about one second for MP4 / MOV fragments). Playback of a growing file stays
behind its end by the **live buffer** (2 s by default, Settings). When the player reaches the end of the available
material it shows **WAITING FOR BUFFER** with the amount collected, and continues by itself. If the recording is paused
or stopped, the player plays to the last frame and waits there. Playing faster than 100% drops back to 100% when it
catches up with the recording.

## Player and markers

- Play / pause, frame and second steps, a timeline with scrubbing and mouse-wheel zoom, and **LIVE**.
- Speed 0% (still picture) to 200%, forward only, without frame interpolation in slow motion.
- **A/B points**, repeat A–B, add A–B to the playlist.
- **Mark the last** 1, 2, 3, 5, 10, 15 or 30 seconds, or four custom lengths (right-click a button to change it). They
  end at the playhead (default) or at the live end (`FROM LIVE`). A marker that starts in the previous part of a split
  recording becomes two consecutive playlist entries, played without a break when **Auto next** is on.
- **Recorder markers** (set in ISO Recorder 3.9 or newer) appear as yellow flags on the timeline; hover one for its
  name. **‹ REC** and **REC ›** jump to the previous and next one in the open file; **+ REC** adds the last one at or
  before the playhead to the playlist, from 8 s before it to 2 s after it, under its name.
- **Split recordings**: the player continues with the next part by itself; **LIVE** jumps to the newest part.
- A double click on a recording starts it: a growing one at its live end, a finished one from the first frame. With
  **Auto play after double click** off (under the list) it only opens.

## Playlist

The playlist has its own player: cue, play, previous / next, automatic cut to the next marker, loop, drag to reorder,
edit in / out / speed, save and load.

- **New markers** have 100% speed; change it per marker (right-click, or **EDIT…**).
- **Speed**: until you change the speed of the playlist player, every marker plays at its own. After you change it
  (slider, buttons, keys, OSC, MIDI, Stream Deck), the following markers keep it — switch **Keep the last set speed** off
  in Settings to always use the speed of the marker. 0% is not remembered; a new or loaded playlist starts afresh.
- A double click on a marker plays it. With **Auto play after double click** off (under the playlist) it is only cued.
  The file list and the playlist have their own option; both are on by default and remembered.

### Playlist files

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

## Outputs and sound

- Each player has a view in the window and its own **NDI** source (`ISO GrowingPlayer` and
  `ISO GrowingPlayer Playlist`, names configurable). Switch it on with **NDI** in the title bar of the player.
- The **NDI format** follows the file. When it changes, the source restarts under the same name (receivers reconnect).
  Choose a fixed resolution and frame rate in Settings if your recordings differ — recommended on air.
- NDI outputs send a continuous stream: the still frame and silence while paused.
- One player at a time can be monitored on a local audio device (headphones button).
- Sound plays at 100% only. Settings can enable it between 50% and 200% (the pitch changes).

## Keyboard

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
| `[` `]` | Previous / next recorder marker |
| `K` | Add the recorder marker to the playlist |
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
All paths, feedback messages and default MIDI notes: [Remote-Control.md](Remote-Control.md).
