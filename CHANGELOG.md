# Changelog

## 0.5

- **Recorder markers** (ISO Recorder 3.9 and newer): shown on the timeline with their names; **‹ REC** / **REC ›** jump to the
  previous / next one, **+ REC** adds it to the playlist (8 s before, 2 s after). Keys `[`, `]`, `K`; OSC
  `/isogp/player/recmarker/previous|next|add`, MIDI and the Companion module.
- **Markers across a part boundary**: a marker (recorder marker or “last N seconds”) that starts in the previous part of
  the recording is added as two consecutive playlist entries, played without a break when *Auto next* is on.
- **Fix: on computers with an older Visual C++ runtime the program could close right after the splash screen.** The
  runtime libraries are now next to the program (installer and ZIP).
- The user guide is included in the packages. New splash screen number and screenshot.
- Version 0.4 was skipped.

## 0.3 (2026-11-30)

First public release: a replay player for ISO Recorder recordings that are still growing.

- List of recordings from a folder, plus single files added from disk (**Add files…**, ☰ menu, `Ctrl+O`, drag and drop):
  channel, recording start time, playable length updated as the file grows, thumbnails, buffer and no-data notes,
  tooltips explaining the badges and states.
- Player: play / pause, steps by frame and by seconds, a timeline with seeking and zooming, a LIVE button, speed 0–200%,
  the time of day of the frame.
- A/B points, A–B repeat, markers from the last 1, 2, 3, 5, 10, 15, 30 s and four custom lengths.
- Marker playlist with its own player: cut to the next clip, loop, speed for each marker, reordering, editing, saving and
  loading; the last set speed is kept for the following markers (optional, on by default).
- **Auto play after double click**, set separately for the file list and for the playlist (on by default).
- Two independent NDI outputs (player and playlist), preview in the window, monitoring on the sound card.
- Editable keyboard shortcuts, shown in the button tooltips.
- Remote control by OSC (UDP, default port 8100) and MIDI with status feedback, button lights and MIDI learn, off by
  default (`docs/Remote-Control.md`); a Bitfocus Companion module for Stream Deck.
- MP4 / MOV (growing), MKV, MPEG-TS; H.264, H.265, AV1, ProRes; AAC sound.
- Languages: English, Polish, German, Spanish, Italian, French.
- Third-party notices and the licence texts of the bundled libraries are part of the packages.
