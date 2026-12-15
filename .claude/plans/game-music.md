# Plan: game audio, part 4: streamed music files (9.17h4)

After 9.17h3 ([`game-sound.md`](game-sound.md)): uses its stream, thread pacing and resampler.

## Goal

`game_music_file(path, loop)`: a WAV or MP3 background track, decoded a block at a time by the audio thread and mixed into the game's stream with the sample voices.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game audio (9.17h)". What the code needs beyond it:

```c
int game_music_file(const char *path, bool loop);  // 0, or -1/errno (ENOENT, EINVAL not WAV/MP3, EBUSY no stream); replaces any music (tune or file)
```

- Opens the file with `af_open` in the caller (so errors return at once), opens the stream if needed, then hands the `af_t` to the thread. The thread reads what each 256-frame block needs (`af_read` into a small buffer, resampled with h3's resampler), × `game_music_level`. At the end: loop → `af_seek(a, 0)`; else `af_close` and `game_music_playing` false. A read error mid-track: logged `game: music: <path>: <strerror>`, the music stops.
- Music is now a tune (h2) or a file: `game_music_stop/_level/_playing` and `game_audio_pause` cover both; starting one stops the other.
- Decoding runs with the lock released (decode into the thread's own buffer, then lock to mix), so game calls never wait on an MP3 frame. Thread stack: measure with an MP3 (11.11a's numbers); raise if needed.

## Steps

1. `game_music.c` gains the file kind; `game.h`.
2. Host tests in `test_game_audio.c`: a WAV fixture file in a temp dir, through the fake backend.
3. `gametest` sound mode: music file from the WAV it wrote in h3's check → 0, `playing` true; non-looping short file → false after its length + 200 ms; missing → ENOENT.
4. Docs: `doc/game/audio.md` "Music files" (formats, CPU cost of MP3, one music at a time); `doc/game/game-h.md`.
5. Code map; COVERAGE.
6. `make test`, `BOARD_TEST_ARGS="game" make board-test`. TASKS.md: h4 done; delete this plan.

## Tests

- Host: a 0.1 s WAV, not looping: the frames written match it (resampled), then `playing` false and the file closed; looping: the start repeats after the end; a tune then a file: the tune's notes released; level 50 halves; pause stops reading (no frames consumed while paused); bad path → ENOENT before the thread sees anything.
- Board: gametest (step 3). By hand: an MP3 track behind a game with effects, no stutter in the drawing.

## Open

- Nothing provisional.

## MOD (11.12b)

`<audiofile.h>` also opens `.mod` files (one MOD per process, a second open is `EBUSY`). When this is built: `game_music_file` closes the current music file before `af_open` of the new one (so MOD to MOD changes work); `game_sound_load` of a MOD while MOD music plays returns -1 with `EBUSY` (document it in `doc/game/audio.md`); `gametest` sound mode: `game_music_file` of `tone.mod` returns 0, `playing` is true, then false after its length + 200 ms. Plan `mod-play.md` step 6 was skipped for this reason.
