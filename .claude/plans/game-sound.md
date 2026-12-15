# Plan: game audio, part 3: samples and the PCM stream (9.17h3)

After 9.17h1 ([`game-sfx.md`](game-sfx.md)) and h2. Needs 11.3c2 (`ace_pcm_open`) and 11.11c (`<audiofile.h>`, `af_open_mem`) developed: check `sdk/audiofile/` (or wherever [`audiofile.md`](audiofile.md) put it) exists first.

## Goal

Loaded samples: `game_sound_load/_load_mem/_play/_free`, mixed by the audio thread into the game's one PCM stream (44.1 kHz stereo 16-bit), which opens on first use.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game audio (9.17h)" (one stream, lazy open, mix format, resampler, limits). What the code needs beyond it:

```c
int  game_sound_load(const char *path);            // handle >= 0, or -1/errno (ENOENT, EINVAL not WAV/MP3, ENOMEM, ENOSPC 32 handles, EBUSY no PCM stream)
int  game_sound_load_mem(const void *buf, size_t n); // same, from memory (decoded, buf not kept)
int  game_sound_play(int snd, int level);          // 0, or -1/errno (EBADF unknown handle, EINVAL level); the oldest voice is stolen when 8 play
void game_sound_free(int snd);                     // stops its voices; unknown handle ignored
```

- **Load:** `af_open`/`af_open_mem`, read the whole sound as 16-bit (its own rate and channels, `af_info_t`), keep it in a `malloc`'d PSRAM buffer. The stream is opened at the first successful load (before decoding, so EBUSY fails fast): `ace_pcm_open(44100, 16, 2)`.
- **Backend:** `game_audio_backend.h` gains `ga_pcm_open()`, `ga_pcm_write(const int16_t *, size_t frames)` (blocking), `ga_pcm_close()`; the fake records the written frames.
- **Mixer** `game_mix.c`, pure: `mix_block(int16_t *out, int nframes)` over the voices: each voice has a 32.32 (or 16.16) fixed-point position and step = rate/44100; linear interpolation; mono to both sides; sum in 32-bit, × level/100, clamp to 16-bit. The same resampler code is reused by h4's music file (write it as a function over a source, not inline in the voice loop).
- **Thread pacing:** while the stream is open, each loop: lock, `gaudio_step(now)`, mix 256 frames, unlock, then `ga_pcm_write` outside the lock (it blocks). The 5 ms sleep is used only while no stream is open. Stack: measure; start at 8 KB.
- **Pause:** voices freeze (the mixer writes silence while paused, so the stream doesn't underrun-log).
- **Size:** `ACE_GAME` now pulls in `<audiofile.h>` (WAV, minimp3, MOD). Add their sources to `ACE_GAME` in `sdk/ace-program.cmake:69` and `sdk/ace.mk:57`. Andre accepted the growth (`gamedemo` ~55 KB to ~91 KB, 2026-12-15): no opt-in list. Start from stash `queue: 9.17h3 skipped` (two exist with that name; keep the newer one, after checking it, and drop the other) and fix `game_sound_load` of a MOD: `EBUSY` only while MOD music plays, not `EINVAL` always.
- **Assets:** public domain samples (sound, images) may be downloaded from the internet; note the source in the commit.

## Steps

1. Backend PCM calls (real and fake); `game_mix.c`; `game_sound.c`; the API in `game.h`; build lists (and the size check).
2. Host tests: `sdk/game/test/test_mix.c` (pure mixer) and sound cases in `test_game_audio.c`, with a small WAV fixture built in the test (header + samples in a byte array) and the MP3 fixture from 11.11b's tests if one is checked in.
3. `gametest` sound mode: write a short WAV to `/tmp` (or `/sd/tmp`) from code, `game_sound_load` it → handle; play → 0; free; a missing file → ENOENT; with `player` or `pcmtest` holding both streams (if easy to arrange; else skip) → EBUSY.
4. Docs: `doc/game/audio.md` "Samples" (formats, memory use, 8 voices, the stream rule and EBUSY); `doc/game/game-h.md`.
5. Code map; COVERAGE.
6. `make test`, `BOARD_TEST_ARGS="game" make board-test`. TASKS.md: h3 done; delete this plan.

## Tests

- Mixer: one mono 44.1 kHz voice at level 100 → the same samples on both sides; level 50 halves; a 22,050 Hz voice → each sample twice-ish with interpolated midpoints; a 48 kHz voice's length shrinks to 44100/48000; two full-scale voices clamp, no wrap; a voice ending mid-block frees and the rest is silence.
- Sound API (fake): the first load opens the stream once; a second doesn't; a fake EBUSY → -1/EBUSY and no handle; 33rd load → ENOSPC; play an unknown handle → EBADF; the 9th play steals the oldest; free during play stops it; pause writes silence; `game_close` closes the stream and frees all.
- Board: gametest (step 3). By hand: a WAV effect over a tune.

## Open

- Nothing provisional.

## MOD (11.12b)

A MOD is one per process: `game_sound_load` of a MOD while MOD music plays returns -1 with `EBUSY`. See `game-music.md` "MOD (11.12b)".
