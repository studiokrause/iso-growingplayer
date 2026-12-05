# ISO GrowingPlayer

Controls **ISO GrowingPlayer 0.3 or newer** from Bitfocus Companion / Stream Deck over OSC (UDP).

## Setup

1. In ISO GrowingPlayer open **☰ → Remote control (OSC, MIDI)…** (a section of Settings), tick **Listen for OSC commands (UDP)**,
   keep **Send the status back to the sender** ticked and press OK. Default port: 8100.
2. Add this connection, enter the address of the computer running the player (`127.0.0.1` for the same computer) and the OSC port.
3. The connection turns green when the player answers. The module asks for the status every 5 seconds; the player answers to the
   address and port the request came from. If your firewall blocks it, set a fixed **Local UDP port** and allow it.

ISO Recorder uses port 8000 and the player 8100, so both can be controlled on one computer.

## Actions

- **Player: transport** — play, pause, play / pause, live, start, end, one frame, 1 s and 5 s back / forward.
- **Player: speed** — 0, 25, 33, 50, 100, 150, 200 %, any value, ±5 %.
- **Player: A–B** — set A / B, clear, play, repeat, add to the playlist.
- **Player: mark the last seconds** — 1, 2, 3, 5, 10, 15, 30 s, any number of seconds, C1–C4; where they end (playhead / live).
- **Files** — open file 1–16 of the list (automatically, at the live end or from the start), next / previous file.
- **Playlist: transport** — play, pause, stop, previous / next marker, auto next, loop.
- **Playlist: speed** — 25, 50, 100 % or any value (kept for the following markers when the option in Settings is on).
- **Playlist: marker** — cue or play marker 1–32, select, act on the selected marker.
- **Outputs** — NDI of each player on / off / toggle, monitoring of one player.

## Feedbacks

Playing, waiting for the buffer, at the live end, speed of a player, A / B set, repeat, auto next, loop, NDI, monitoring,
state of a file in the list, file open in the player, current marker.

## Variables

`online`, `version`, `files`, for the player `player_state`, `player_speed`, `player_position`, `player_duration`,
`player_channel`, `player_file`, `player_time`, `player_buffer`, for the playlist `playlist_state`, `playlist_speed`,
`playlist_count`, `playlist_current`, `playlist_name`, `playlist_position`, `playlist_left`, for files 1–16
`file_N_name`, `file_N_channel`, `file_N_status`, `file_N_duration`, and for markers 1–32 `playlist_N_name`,
`playlist_N_channel`, `playlist_N_length`, `playlist_N_speed`.

## Presets

Ready-made buttons: player transport, speed 25 / 50 / 100 % and the others, A–B, marking, playlist transport and speed
25 / 50 / 100 %, marker tiles 1–16, file tiles 1–16, outputs and status.

The OSC paths, the MIDI note map and more: `docs/Remote-Control.md` in the ISO GrowingPlayer package.

ISO GrowingPlayer 0.5 adds the recorder marker commands (previous, next, add to the playlist) to the A-B action.
