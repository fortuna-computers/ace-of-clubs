# Plan: game audio, part 2: MML tunes (9.17h2)

After 9.17h1 ([`game-sfx.md`](game-sfx.md)): uses its audio thread, `gaudio_step` and the fake audio backend.

## Goal

Synth music: `game_music_mml(text, loop)` plays a tune of up to 4 voices on the synth, stepped by the audio thread; `game_music_stop/_level/_playing`; `game_audio_pause` pauses it.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game audio (9.17h)" (the MML dialect, the limits, LOW priority). What the code needs beyond it:

```c
int  game_music_mml(const char *mml, bool loop);   // 0, or -1/errno (EINVAL bad text, ENOMEM); replaces any music
void game_music_stop(void);                        // releases the notes
void game_music_level(int level);                  // 0-100, default 100; scales the v values; out of range clamped
bool game_music_playing(void);                     // false after a non-looping tune ends
```

- **Parser** `game_mml.c`, pure (no backend, no `game.h` state): `int mml_parse(const char *text, mml_tune *out, char *err, size_t errlen)` turns the text into one event list per voice (`{int64 at_us; enum ON/OFF; wave, hz, level, env}`), with repeats expanded (`[ ... ]n`, n 2-99, nesting up to 4; bad → error). Times in µs from the tempo (`t` 32-255 BPM, default 120; a quarter note is one beat). Defaults per voice: `o4 l4 v80 w0`, synth default envelope. Note hz: equal temperament from A4 = 440 (`a` in `o4`); octaves 0-8. Lengths 1, 2, 4, 8, 16, 32, 64 with dots (each dot adds half the previous). A note's OFF comes at 7/8 of its length (articulation; a tie `&` joins two notes with no OFF: include it, it is short). `w3` (noise): the note's hz is used as the noise rate. Whitespace and `|` (bar lines) ignored. `t` in any voice sets the tune's one tempo from that point (all voices: keep it simple: the tempo is global and must appear before the first note of voice 1, else EINVAL "t only at the start of voice 1"). Errors name voice and column: `mml: voice 2 col 14: bad length 3`. Upper limits: 4 voices, 4096 events per voice after expansion (ENOMEM-like EINVAL "tune too long").
- **Player** (`game_music.c`): holds the parsed tune, its start time and a cursor per voice; `gaudio_step` sends due events (`ga_synth_play` at `ACE_SYNTH_LOW`, release at OFF). A refused play (EBUSY: no free channel, LOW never steals) skips that note silently (counted, logged once per tune). At the end: loop → restart at the next step with the times shifted; else stop. Level: note level × music level / 100. Pause: releases sounding notes and freezes the clock; resume continues from the paused time (notes resume at the next event, not mid-note).
- h4 later makes "music" either a tune or a file: keep the current music behind a small `kind` field so h4 adds the file kind.
- **Tutorial:** Catch gets a short looping two-voice tune (an original one, 4-8 bars, written by DEVELOP) under step 6.

## Steps

1. `game_mml.c` (+ a private `game_mml.h`), `game_music.c`, the API in `game.h`.
2. Host tests `sdk/game/test/test_mml.c` (parser, pure) and player cases in `test_game_audio.c`; `test/host.mk`.
3. `gametest` sound mode: a valid tune → 0 and `game_music_playing` true; a bad one → -1/EINVAL; stop → false.
4. Docs: `doc/game/audio.md` gains "Music: MML" (the full dialect as a table, an example, errors, limits); `doc/game/game-h.md`; tutorial step 6's tune.
5. Code map; COVERAGE.
6. `make test`, `make examples-test`, `BOARD_TEST_ARGS="game" make board-test`. TASKS.md: h2 done; delete this plan.

## Tests

- Parser: `t120 c4` → one ON at 0 with 261.63 Hz (±0.1) and an OFF at 437.5 ms; `a` in `o4` is 440; `c+`, `c#`, `d-` equal; `>`/`<`/`o` bounds (o9 → error); dotted 4 = 750 ms at 120; `l8` default; `r` makes no event; `[cd]3` gives 6 notes; nested repeats; `&` ties; `v`/`w`/`E` apply to later notes; 5 voices → error; bad length, unknown letter, unclosed `[` → errors with the right voice and column; `|` and spaces ignored.
- Player (fake backend, `gaudio_step` with chosen times): events go out at their times, LOW priority; EBUSY skips one note and the rest plays; non-looping ends → `playing` false; looping restarts; `game_music_level(50)` halves levels; pause releases and resume shifts times; `game_music_mml` while playing replaces (old notes released); `game_music_stop` releases.
- Board: gametest checks (step 3). By hand: hear the tutorial tune.

## Open

- Nothing provisional.
