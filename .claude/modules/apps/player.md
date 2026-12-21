# WAV, MP3 and MOD playback (`sdk/wav/`, `sdk/mp3/`, `sdk/mod/`, `sdk/audiofile/`, `play`, `player`; tasks 11.10-11.12)

Three parts over the kernel's PCM streams (11.3c, `ace_pcm_open`): the WAV
reader library `sdk/wav/` (`<wav.h>`), the shell program `play` and the WM
music player `player`. Behavior: `doc/developer/wav.md` (11.10a),
`doc/user/apps/shell/play.md` (11.10b), `doc/user/apps/gui/player.md`
(11.10c1). Plans: [`wav-lib.md`](../../plans/wav-lib.md) (11.10a),
`player-app.md` (11.10c1, c2; deleted); MP3 (11.11): [`mp3-smoke.md`](../../plans/mp3-smoke.md) (11.11a),
[`mp3-lib.md`](../../plans/mp3-lib.md) (11.11b), [`audiofile.md`](../../plans/audiofile.md) (11.11c); behavior in
`doc/developer/mp3.md` and `doc/developer/audiofile.md`. MOD (11.12):
`mod-lib.md` (11.12a; deleted), `mod-play.md` (11.12b; deleted); behavior in
`doc/developer/mod.md`.

## Code map

- `sdk/wav/wav.h`, `wav.c`: the WAV reader (11.10a; `ACE_WAV` in `sdk/ace.mk` and `ace-program.cmake`).
- `sdk/wav/test/test_wav.c`: its host test (`test/host.mk`).

- `sdk/mp3/mp3.h`, `mp3.c`: the MP3 reader over minimp3 (11.11b; `ACE_MP3` in `sdk/ace.mk` and `ace-program.cmake`); `sdk/mp3/test/test_mp3.c` (host) with fixtures `*.mp3` made by `make_fixtures.sh` (needs the PC's ffmpeg).

- `sdk/xm/`: the XM reader (16.39c): `xmfile.h`, `xmfile.c` over libxm (`src/` unchanged, `xm.h` by hand, `libxm_{xm,load,play}.c` wrappers, `xm_config.h` build options and math shims, `compat/stdbit.h`; `README.ace`); `ACE_XM`; host test `test/test_xmfile.c` with `make_xm.py` fixtures; board smoke `programs/tests/xmsmoke/`.

- `sdk/audiofile/audiofile.[ch]`: one reader over WAV, MP3 and MOD (`mod_sniff`) by sniffing the first bytes (11.11c; `ACE_AUDIOFILE`); `test/test_audiofile.c` (host). `play` and `player` link it.

- `programs/sh/play/`: `play.c` (the program), `play_core.[ch]` (time and info text, seek, key parser), `test/test_play.c` (host), `make_tone_wav.py` (made `programs/tests/tone.wav`) (11.10b); board test `test/board/audio.t`.

- `programs/wm/player/`: `player.c` (the window: one custom widget, playback, keys), `player_core.[ch]` (7-segment bits, title scroll, folder playlist, seek arithmetic; `pl_playlist` also returns the count, with the index through a pointer), `test/test_player.c` (host) (11.10c1). 9.15c: the button and state icons are the art sheet's `pl_*` images (`player_art_data.[ch]`, generated), drawn as runs by `draw_art`. It links `programs/sh/play/play_core.c` for `play_seek_target` (`program_sources_player` in `kernel/main/rom.cmake`). Start menu entry in `programs/etc/start.menu`; Files opens `.wav` (`FO_PLAYER`).

- `programs/wm/player/player_fft.[ch]` (Q15 radix-2 FFT, Hann window, 16 log-spaced bands to levels 0..6), `test/test_player_fft.c` (host) (11.10c2). `player.c` keeps a mono ring of the fed frames and a 66 ms `spec_timer` that runs only while there is something to move.

- `sdk/mod/mod.h`, `mod.c` (the MOD reader, 11.12a; `#include`s `micromod.c`; `ACE_MOD` in `sdk/ace.mk` and `ace-program.cmake`), `micromod.c`/`.h` (upstream unchanged; `README.ace`, `LICENSE`), `sdk/mod/test/test_mod.c` (host) with fixtures `*.mod` made by `make_mod.py`; `programs/tests/tone.mod` is a copy of `tone.mod`.
- `sdk/mp3/minimp3.h` (upstream unchanged; `README.ace`, `LICENSE`), include dir `-I sdk/mp3` in `sdk/ace.mk` and `ace-program.cmake`; `programs/tests/mp3smoke/` (board measurement, not in the battery), fixtures `programs/tests/tone.mp3`, `tone128.mp3` made by `programs/tests/make_tone_mp3.sh` (11.11a).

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
  stack (PSRAM). The smoke test (11.11a, done) measured 17.5 KB of stack
  (so 16 KB is too little; 32 KB stays) and 2.4-3.0 ms per 26 ms frame
  (real-time factor 8.8-10.8, mono 64k and stereo 128k), well inside the
  8 ms budget; `/sys/tests/mp3smoke file` reruns it. Fixtures made once with the host's ffmpeg (not
  a build dependency). No Lua binding. Why: MP3 stays out of the kernel
  (audio.md "MP3 stays out of the kernel"); one interface for every
  front end; the rest a defaults sheet Andre accepted.

- **2026-12-14, MOD playback (11.12).** Andre's picks: vendor **micromod**
  (Martin Cameron, BSD-3, C, integer math, computes the song's length; over
  pocketmod, no length, and writing our own) unchanged into `sdk/mod/`, and
  a reader `<mod.h>` with the readers' shape (`mod_open`, `_mem`, `read`,
  `seek`, `tell`, `close`) behind `<audiofile.h>` as `AF_MOD`
  (`af_info_t.mod_channels`, 0 for WAV/MP3). Output always 44100 Hz stereo
  (the mixer's rate). `mod.c` `#include`s `micromod.c` to reach its static
  tick code: seek restarts the song and steps ticks without mixing
  (precise to a tick, ~20 ms). micromod's state is global, so one MOD per
  process: a second open is `EBUSY`. The whole file is loaded (PSRAM),
  over 4 MB `EFBIG`. Formats: what micromod takes (31-instrument MODs,
  M.K./M!K!/FLT4/FLT8/xCHN/xxCH, up to 32 channels); 15-instrument
  Soundtracker files have no signature and are `EINVAL`. The song ends at
  micromod's end (the first jump back to an order already played); length
  exact. If micromod pans hard (LRRL), `mod.c` blends 25 % of each side
  into the other (fixed). `af_open` reads 1084 bytes and sniffs RIFF/WAVE,
  then the MOD signature at 1080, then ID3/MPEG sync. Front ends: `.mod`
  in the playlist, filter and Files; the title stays the file name.
  Background playback: Andre's pick is the game library, whose
  `game_music_file` (9.17h4) already streams any `<audiofile.h>` format on
  its audio thread, so MOD music needs no new call. Fixtures from a host
  Python script. No Lua binding. Why: a proven replayer (timing quirks are
  easy to get wrong); one reader interface for every front end and games.
  The rest a defaults sheet Andre accepted.

- **2026-12-15, XM playback (16.39).** Andre's pick: vendor **libxm**
  (Artefact2, WTFPL, XM only, ~3k lines, no allocation, float mixing) into
  `sdk/xm/` **beside** micromod (over libxmp-lite replacing micromod, and
  jar_xm). Reader `<xmfile.h>` (prefix `xmf_`; libxm's own header is
  `xm.h`) with `<mod.h>`'s shape, int16 stereo at 44100 Hz, several open per
  process (libxm has no globals), files over 8 MB `EFBIG`. libxm has no
  length call and calls its seek broken: length and seek by a fast scan at
  1000 Hz with the loop count at 1 (the song ends at its first loop). Built
  with int16 samples, linear interpolation and ramping on (quality first;
  ramping off first if the board smoke is too slow), verbose off. Behind
  `<audiofile.h>` as `AF_XM`; `af_info_t.mod_channels` keeps its name and
  holds an XM's channels too ("tracker channels"). Front ends: `.xm` in
  play, player, Files; game music gets it through `af_open`. Toolchain gaps
  (no `<stdbit.h>`, no float math in the ABI) are shims in `sdk/xm/compat/`.
  First subtask is a build-and-speed smoke that stops on failure. Why: the
  smallest change; MOD stays on its proven replayer. The rest a defaults
  sheet Andre accepted. Plan `plans/xm.md`.
- **2026-12-20, XM speed (18.4.1).** (Andre, planning interview.) Measure first (load time, ms per
  mixed block), then cheap fixes: single-precision math (the S3's FPU has no double), interpolation
  and ramping off, the length from a lazy or coarser scan, 22050 Hz if still short. XM stays if a
  typical 8-channel file loads in under 2 s and plays with no missed audio block; otherwise a
  follow-up task removes XM (MOD stays on micromod).
  **Updated 2026-12-20** (Andre, after the measurements in `.claude/queue-logs/33.stop`): only the
  cheap fixes (length scan without mixing, single-precision `exp2f`/`sqrtf`, `-O2`; interpolation
  and ramping stay on). XM stays even though a 32-channel file misses the targets (opens in ~6 s,
  worst block 7.6 ms against 5.8 ms); no removal task. Lazy length, 22 kHz mixing and a deeper
  output buffer were not taken.

## Open

- Heavy (32-channel) XM files still stutter now and then: the worst mixed block (7.6 ms) is over
  the 5.8 ms budget while the average (4 ms) is under; a deeper output buffer would absorb it
  (DECISIONS "XM speed (18.4.1)").
- A Lua binding for `<wav.h>` (and the PCM fd), if a Lua game needs sound.
- IMA ADPCM decoding (~80 lines) if old game or voice files turn up.
- MP3 ID3 titles (`TIT2`/`TPE1`) in the player's title, instead of the file name.
- Trimming the MP3 encoder delay/padding (LAME tag) for gapless playback.
- MOD song name (20 bytes) as the player's title instead of the file name.
- Two MODs at once in one process (per-instance replayer state), if a game needs a MOD sample while MOD music plays.
