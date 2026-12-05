# ISO GrowingPlayer — Remote control (OSC, MIDI, Stream Deck)

Version 0.5. Control both players from a show-control desk, a tablet (TouchOSC and similar), a Stream Deck or a MIDI
controller.
OSC and MIDI run the same commands as the buttons of the program, so they behave the same.

- [Quick start](#quick-start)
- [OSC](#osc) — commands, feedback, examples
- [MIDI](#midi) — default notes, faders, learn, button lights
- [Stream Deck (Bitfocus Companion)](#stream-deck-bitfocus-companion)
- [Notes and limits](#notes-and-limits)

## Quick start

1. Open the **☰ menu → Remote control (OSC, MIDI)…** (a section of Settings).
2. For OSC tick **Listen for OSC commands (UDP)**; the default port is **8100** (ISO Recorder uses 8000, so both run on
   one computer). For MIDI tick **Use MIDI** and choose the input (buttons and faders) and, for button lights, the output.
3. Press **OK**. The status bar shows `Remote control: OSC :8100, MIDI in`.

Nothing is switched on by default; the program does not open a network port until you tick the box.

## OSC

OSC 1.0 over **UDP**, messages and `#bundle`. Integer, float and string arguments are understood.
Send commands to `<IP of the computer>:8100`.

Rules:

- A button command (marked *button* below) with the argument **0** is ignored, because many surfaces send 1 when a button is
  pressed and 0 when it is released. No argument, or a non-zero one, runs it.
- A *value* command needs a number; 0 is a normal value there (`speed 0` stops the picture).
- Unknown paths, numbers out of range and damaged data are ignored.
- Files are numbered from **1** as they appear in the list (newest recording first — the numbers move when a new recording
  appears). Markers are numbered from **1** as in the playlist.

### Player

| Path | Kind | Effect |
| --- | --- | --- |
| `/isogp/player/play` `pause` `toggle` | button | Play, pause, switch |
| `/isogp/player/live` | button | Go to the live end of the recording |
| `/isogp/player/start` `end` | button | Start / end of the file |
| `/isogp/player/frame/back` `forward` | button | One frame |
| `/isogp/player/jump/-5` `-1` `1` `5` (any number) | button | Jump by that many seconds |
| `/isogp/player/jump` | value, seconds | Relative jump |
| `/isogp/player/step` | value, frames | Relative step |
| `/isogp/player/seek` | value, seconds | Position from the start of the file |
| `/isogp/player/position` | value, 0…1 | Position as a part of the file (fader) |
| `/isogp/player/speed` | value, percent 0…200 | Speed |
| `/isogp/player/speed/0` … `/speed/200` | button | Speed preset (any whole number 0–200) |
| `/isogp/player/speed/up` `down` | button | ±5% |
| `/isogp/player/a` `b` | button | Set point A / B at the current frame |
| `/isogp/player/ab/clear` `play` `add` | button | Clear A–B, play A–B, add A–B to the playlist |
| `/isogp/player/ab/loop` | button | Repeat A–B on / off |
| `/isogp/player/recmarker/previous` `next` | button | Jump to the previous / next ISO Recorder marker |
| `/isogp/player/recmarker/add` | button | Add the recorder marker to the playlist |
| `/isogp/player/loop/on` `off` | button | Repeat A–B, set directly |
| `/isogp/player/mark/1` `2` `3` `5` `10` `15` `30` (any number) | button | Mark the last N seconds into the playlist |
| `/isogp/player/mark` | value, seconds | The same with a value |
| `/isogp/player/custom/1` … `4` | button | Mark the last C1 … C4 seconds |
| `/isogp/player/from/live` `playhead` `toggle` | button | Where "the last N seconds" end |
| `/isogp/player/from` | `"live"` / `"playhead"` | The same with a value |

### Files

| Path | Kind | Effect |
| --- | --- | --- |
| `/isogp/file/N` | button | Open file N (growing: playing at the live end; finished: paused on the first frame). The *Auto play after double click* option concerns the mouse only |
| `/isogp/file/N/live` `start` | button | Open at the live end / from the start |
| `/isogp/file/open` | value: number, or text | Open by number, or the first file whose name contains the text |
| `/isogp/file/next` `previous` | button | The next / previous file in the list |

### Playlist

| Path | Kind | Effect |
| --- | --- | --- |
| `/isogp/playlist/play` `pause` `toggle` `stop` | button | Transport of the playlist player (stop = back to the in point) |
| `/isogp/playlist/next` `previous` | button | Next / previous marker |
| `/isogp/playlist/cue/N` | button | Cue marker N (first frame, paused) |
| `/isogp/playlist/playclip/N` | button | Play marker N now |
| `/isogp/playlist/cue` | value, number | Cue by value |
| `/isogp/playlist/select/N` `next` `previous` | button | Select a marker without touching the output |
| `/isogp/playlist/select` | value, number | Select by value |
| `/isogp/playlist/selected/cue` `play` `toplayer` `remove` `update` | button | Act on the selected marker (`update` = take A–B of the player) |
| `/isogp/playlist/selected/speed` | value, percent | Save a speed in the selected marker |
| `/isogp/playlist/speed` | value, percent 0…200 | Playback speed (kept for the following markers, see below) |
| `/isogp/playlist/speed/25` `50` `100` … | button | Speed preset |
| `/isogp/playlist/auto` `loop` | button | Automatic next / loop the list, on / off |
| `/isogp/playlist/auto/on` `off`, `/loop/on` `off` | button | Set directly |

With **Keep the last set speed** on (Settings, default), a speed set by any of these paths — like one set on the screen —
is kept for the following markers instead of their own speed. `0` is not remembered.

### Outputs

| Path | Kind | Effect |
| --- | --- | --- |
| `/isogp/ndi/player` `playlist` | button, or value 1 / 0 | Without argument: toggle. With a number: on (non-zero) / off (0) |
| `/isogp/ndi/player/on` `off` `toggle` (also `playlist`) | button | Set directly |
| `/isogp/monitor/player` `playlist` `off` | button | Local sound monitoring (the same button again switches it off) |
| `/isogp/status` | – | Send the full state now (also keeps the sender registered) |

### Feedback (status)

The program sends the status **to the address and port the last command came from**. The first message from a new sender
is answered with the full state; after that only **changes** are sent (up to 10 times a second). A sender is remembered for
20 seconds after its last message: send `/isogp/status` every 5 seconds or so as a keepalive.
**Also send status to** (address and port, default port 9100) is an optional fixed target that always gets the status.

| Path | Type | Value |
| --- | --- | --- |
| `/isogp/version`, `/isogp/folder` | string | Program version, source folder |
| `/isogp/files` | int | Number of files in the list |
| `/isogp/file/N/name` `channel` `start` `duration` | string | Files 1–16: name, channel, start time, playable length `HH:MM:SS` |
| `/isogp/file/N/seconds` | float | Playable length in seconds |
| `/isogp/file/N/status` | string | `BUFFER`, `GROWING`, `NO DATA`, `FINISHED`, `UNREADABLE`, `PROBING`, `NONE` |
| `/isogp/player/state`, `/isogp/playlist/state` | string | `EMPTY`, `LOADING`, `PAUSED`, `PLAYING`, `BUFFER` (waiting), `END` |
| `…/playing` `waiting` `ndi` | int | 1 / 0 (both players) |
| `…/speed` | int | Percent (both players) |
| `/isogp/player/file` `channel` `time` | string | Open file, channel, time of day of the frame |
| `/isogp/player/filenumber` | int | Its number in the list (0 = none) |
| `/isogp/player/position` `duration` | string | Timecode `HH:MM:SS:FF` |
| `/isogp/player/seconds` `length` | float | The same in seconds |
| `/isogp/player/growing` `live` | int | File is being recorded; playing at the live end |
| `/isogp/player/buffer` `buffer/need` | float | Seconds behind the end of a growing file (0 for a finished one), required buffer |
| `/isogp/player/a` `b` `ab/loop` | int | A set, B set, repeat on |
| `/isogp/player/from` | string | `playhead` / `live` |
| `/isogp/player/custom/1` … `4` | float | Lengths of C1 … C4 |
| `/isogp/playlist/count` `current` `selected` | int | Markers; number being played / selected (0 = none) |
| `/isogp/playlist/auto` `loop` | int | 1 / 0 |
| `/isogp/playlist/name` `position` `left` | string | Current marker: name, position in it, time left |
| `/isogp/playlist/N/name` `channel` | string | Markers 1–32 |
| `/isogp/playlist/N/length` | float | Seconds |
| `/isogp/playlist/N/speed` | int | Percent |
| `/isogp/monitor` | string | `player`, `playlist`, `off` |

### Examples

```text
/isogp/file/1/live                 open the newest recording at its live end
/isogp/player/mark/5               the last 5 seconds into the playlist
/isogp/player/speed 50             slow motion
/isogp/playlist/playclip/1         replay marker 1
/isogp/ndi/playlist/on             NDI output of the playlist player on
```

## MIDI

Choose the input in the **Remote control** section of Settings. Every command has an assignment: a **note** or a **CC** message, on a given MIDI
channel or on any. By default each button command is a **Note On** with the number from the table below; the three faders
have no default assignment. A note or CC with value 0 (release) does nothing for buttons.

**Learn:** select a command, press **Learn** (or double-click it), then press a button or move a fader on the controller.
**Clear** removes an assignment, **Reset to defaults** restores the table. Controllers that send CC messages from their
buttons (for example Korg nanoKONTROL2) are set up with Learn.

| Note | Command | Note | Command |
| --- | --- | --- | --- |
| 0 | Player play / pause | 41 | Playlist play / pause |
| 1 | Player play | 42 | Playlist play |
| 2 | Player pause | 43 | Playlist pause |
| 3 | Go to live | 44 | Playlist stop |
| 4 / 5 | Start / end of file | 45 / 46 | Previous / next marker |
| 6 / 7 | Frame back / forward | 47 | Automatic next |
| 8 / 9 | 1 s back / forward | 48 | Loop the list |
| 10 / 11 | 5 s back / forward | 49–51 | Playlist speed 25 / 50 / 100% |
| 12–18 | Speed 0 / 25 / 33 / 50 / 100 / 150 / 200% | 52 / 53 | Select previous / next marker |
| 19 / 20 | Speed −5% / +5% | 54 / 55 | Cue / play the selected marker |
| 21 / 22 | Set A / B | 56 | Selected marker to player |
| 23 / 24 | Clear / play A–B | 57 | Remove selected marker |
| 25 | Repeat A–B | 58 / 59 | NDI player / playlist |
| 26 | Add A–B to the playlist | 60 / 61 | Listen to player / playlist |
| 27–33 | Mark last 1 / 2 / 3 / 5 / 10 / 15 / 30 s | 62–77 | Open file 1–16 |
| 34–37 | Mark last C1–C4 | 78–93 | Cue marker 1–16 |
| 38 | Mark from playhead / live | CC (learn) | Player speed fader (middle = 100%) |
| 39 / 40 | Next / previous file | CC (learn) | Playlist speed fader, player position fader |
| 94 / 95 | Previous / next recorder marker | 96 | Recorder marker to the playlist |

**Button lights:** with an output chosen, the program sends the assigned note or CC with value 127 when the state is
active (playing, paused, live, current speed preset, A or B set, repeat, loaded file number, current marker, NDI,
monitoring) and 0 otherwise. Faders get their current position (for motor faders). Controllers that light their own
buttons may need an "external LED" mode.

## Stream Deck (Bitfocus Companion)

1. In Companion open **Modules → Import module package** and choose `isogrowingplayer-0.5.0.tgz` (download of the release,
   also in the program folder `companion\`).
2. Add the connection **ISO GrowingPlayer**, enter the address of the computer and the OSC port (8100).
3. Drag the ready-made **presets** onto the Stream Deck: player transport, **speed 25 / 50 / 100%** of both players, A–B,
   marking the last seconds, playlist, marker and file tiles, NDI, monitoring and status.

The module needs OSC switched on with **Send the status back to the sender**. Keyboard keys for the same speeds: player
`8` `9` `Backspace`, playlist `Ctrl+8` `Ctrl+9` `Ctrl+Backspace`. Default MIDI notes: player 25 / 50 / 100% = 13 / 15 / 16,
playlist 25 / 50 / 100% = 49 / 50 / 51.

## Notes and limits

- There is **no password**: anyone who can reach the UDP port can control the player. Switch OSC on only in a trusted
  network.
- Windows may ask for a firewall permission the first time a program listens on the network.
- Tested with real UDP packets on the same computer and with injected MIDI messages; the program opened a Korg
  nanoKONTROL2 input, but pressing the physical buttons and its lights have not been tested. The Companion module was
  tested with its own code against the running player, not inside an installed Companion or on a physical Stream Deck.
