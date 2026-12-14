# WAV and MP3 playback (`sdk/wav/`, `sdk/mp3/`, `sdk/audiofile/`, `play`, `player`; tasks 11.10, 11.11)

Three parts over the kernel's PCM streams (11.3c, `ace_pcm_open`): the WAV
reader library `sdk/wav/` (`<wav.h>`), the shell program `play` and the WM
music player `player`. Behavior: `doc/developer/wav.md` (11.10a),
`doc/user/apps/shell/play.md` (11.10b), `doc/user/apps/gui/player.md`
(11.10c1). Plans: [`wav-lib.md`](../../plans/wav-lib.md) (11.10a), [`play-cmd.md`](../../plans/play-cmd.md) (11.10b),
[`player-app.md`](../../plans/player-app.md) (11.10c1, c2); MP3 (11.11): [`mp3-smoke.md`](../../plans/mp3-smoke.md) (11.11a),
[`mp3-lib.md`](../../plans/mp3-lib.md) (11.11b), [`audiofile.md`](../../plans/audiofile.md) (11.11c); behavior in
`doc/developer/mp3.md` and `doc/developer/audiofile.md`.

## Code map

(11.10a creates it with `sdk/wav/`; 11.10b and 11.10c add their files.)

## Decisions

- **2026-12-14, WAV playback (11.10).** One reader library and two front ends:
  `sdk/wav/` (`<wav.h>`, opt-in `ACE_WAV` sources like zlib, a static
  library, not the ABI), the text program `play` (`programs/sh/play/`) and
  the GUI `player` (`programs/wm/player/`). Andre's picks: a GUI and a text
  front end; the reader in the SDK now (over a private file in `play`) so
  11.11 and games can use it; **reader only** (open, read, seek, close, plus
  `wav_open_mem` for games), playback (fd, pause, position) stays in each
  front end; `wav_read` **always gives 16-bit signed** frames: it converts
  8/24/32-bit integer and 32-bit float, keeps the first two of more than 2
  channels, rejects rates outside 8000-48000 Hz and other encodings (ADPCM)
  with `ENOTSUP`, so `wav_info_t` always fits `ace_pcm_open`. Lenient
  parsing: unknown chunks skipped (odd sizes padded), a truncated or
  0/0xFFFFFFFF-sized `data` plays to the end of the file, `data` before
  `fmt ` is `EINVAL`; reads in 4 KB pieces, never the whole file. No Lua
  binding (as the rest of audio, 5.2).
  `play [-q] file...`: plays the files in order; one info line and a
  `1:02 / 3:25` progress line (`\r`, once a second) when stdout is a tty;
  keys in raw mode when stdin is a tty (Space pause, Left/Right ±5 s, `n`
  next, `q`/Ctrl-C quit); a failing file is reported and skipped; exit 0
  all played, 1 some failed, 2 usage.
  `player`: Andre wants it **sleek, in the spirit of Winamp** (own design,
  no copied skin); drawn in code (Andre's pick over an FVB skin or standard
  widgets): one fixed-size dark custom widget, a black LCD with green
  7-segment time digits, scrolling title, format line, state indicator and
  a **16-bar spectrum** (Andre's pick over an oscilloscope; 256-point
  integer FFT, 15 fps, peak caps), a seek bar, vector-icon transport
  buttons and a master-volume bar (no per-stream volume: audio.md "Master
  volume only"). The file's folder is the playlist (alphabetical `.wav`).
  Pause stops writing (up to ~0.19 s of queued sound still plays); the
  position shown is the frames fed minus the ring's depth. No kernel
  change. Why: one reader for every user of WAV; each front end keeps its
  own loop (terminal keys vs. `ui_watch_fd`); a code-drawn look needs no
  artwork. The rest a defaults sheet Andre accepted; the details are in
  the plans.
- **2026-12-14, MP3 playback (11.11).** Andre's picks: vendor
  **minimp3** (CC0, one header, float math on the S3's FPU; over Helix,
  RPSL and many files, and libmad, GPL) unchanged into `sdk/mp3/`, built
  with `MINIMP3_ONLY_MP3`, `MINIMP3_NO_SIMD`, 16-bit output; not
  `minimp3_ex.h` (it scans the whole file for the length). A reader
  `<mp3.h>` with the same shape as `<wav.h>` (`mp3_open`, `_mem`, `read`,
  `seek`, `tell`, `close`), and a thin `<audiofile.h>` (`af_*`) that picks
  WAV or MP3 **by the file's first bytes** and is what `play` and `player`
  call, so a third format touches only the SDK. Same GUI as 11.10, MP3
  added: playlist of `.wav` and `.mp3` together, Files opens `.mp3`.
  Length from the Xing/Info frame count, else a CBR estimate; seek by the
  Xing TOC, else proportional bytes, then resync, reset the decoder and
  drop one frame (bit reservoir); encoder delay/padding not trimmed. ID3v2
  skipped, ID3v1/APE excluded; the title stays the file name. minimp3
  keeps ~16 KB of scratch on the stack: programs using it take a 32 KB
  stack (PSRAM). A smoke test (11.11a) measures speed and stack on the
  board before the rest. Fixtures made once with the host's ffmpeg (not
  a build dependency). No Lua binding. Why: MP3 stays out of the kernel
  (audio.md "MP3 stays out of the kernel"); one interface for every
  front end; the rest a defaults sheet Andre accepted.

## Open

- A Lua binding for `<wav.h>` (and the PCM fd), if a Lua game needs sound.
- IMA ADPCM decoding (~80 lines) if old game or voice files turn up.
- MP3 ID3 titles (`TIT2`/`TPE1`) in the player's title, instead of the file name.
- Trimming the MP3 encoder delay/padding (LAME tag) for gapless playback.
