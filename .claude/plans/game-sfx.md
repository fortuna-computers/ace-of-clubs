# Plan: game audio, part 1: beep, synth effects, the audio thread (9.17h1)

First of the 9.17h series. Needs 11.3a (`ace_beep`) and 11.3b2 (`ace_synth_*` in `<ace/audio.h>`) developed: check that `sdk/include/ace/audio.h` declares `ace_synth_set` before starting.

## Goal

A "Sound" section in `sdk/game/game.h` with `game_beep`, synth effects (`game_sfx_*`), `game_audio_pause`, and the library's audio thread that steps the slides. Later subtasks add MML tunes (h2), samples and the PCM stream (h3), music files (h4) and Lua (h5) to the same thread.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game audio (9.17h)". Read it first. What the code needs beyond it:

- **The whole Sound API** (h1 builds the first block; h2-h4 the rest; put only what is built in `game.h`, in this order):

```c
// ---- Sound (doc/game/audio.md) ----
int  game_beep(void);                              // ace_beep: 0 or -1/errno
typedef struct {
    uint8_t  wave;        // ACE_SYNTH_SQUARE/SINE/TRIANGLE/NOISE
    uint8_t  level;       // 0-100
    uint16_t hz, hz_end;  // slide hz -> hz_end over ms; hz_end 0 = no slide
    uint16_t ms;          // length before release; 0 = held until game_sfx_stop
    ace_adsr_t env;       // all zero = the synth's default (ace_synth_play with NULL)
} game_sfx;
int  game_sfx_play(const game_sfx *s);             // handle >= 0, or -1/errno (EINVAL, EBUSY no channel, ENODEV)
void game_sfx_set(int h, uint32_t hz, int level);  // a playing sfx; stops its slide; stale handle ignored
void game_sfx_stop(int h);                         // release; stale handle ignored
void game_audio_pause(bool on);                    // on: sfx released (h2-h4: music and voices paused)
// h2: game_music_mml, game_music_stop, game_music_level, game_music_playing
// h3: game_sound_load, game_sound_load_mem, game_sound_play, game_sound_free
// h4: game_music_file
```

  `game_sfx_play` validates first (wave 0-3, level 0-100, hz 20-20000, hz_end 0 or 20-20000; else EINVAL, logged `game: sfx: <what>`). The returned handle is the library's own (an index + generation over a table of 16 sfx slots, like the kernel's), not the kernel's: a stolen kernel note makes the slot free on its next step (the kernel's `ESTALE`). Calls before `game_open` or after `game_close`: -1/EBADF (void calls: nothing).
- **Files** (all `sdk/game/game_*.c`, so `ACE_GAME`'s glob picks them up, `sdk/ace-program.cmake:69`, `sdk/ace.mk:57`):
  - `game_audio_backend.h`: the only contact with `<ace/audio.h>`: `ga_beep()`, `ga_synth_play(prio, wave, env, hz, level)`, `ga_synth_set(h, hz, level)`, `ga_synth_release(h)`, `ga_now_us()`. h3 adds the PCM calls. Real one `game_audio_ace.c`; host fake `test/fake_audio.c` records calls and lets a test return `ESTALE`/`EBUSY`.
  - `game_audio.c`: the state (sfx table), the mutex, the thread, and `gaudio_step(int64_t now_us)`: the pure step the thread calls. Tests call `gaudio_step` directly with chosen times; the thread is not started in host tests (`gaudio_start()` called by `game_open` only when the backend says it is the real one, or a test-only flag: DEVELOP's pick, keep it obvious).
  - `game_sfx.c`: `game_sfx_*`, slide math.
- **Slide:** exponential: `hz(t) = hz * (hz_end/hz)^(t/ms)`, computed per step with `powf` (or a fixed-point equivalent); `ga_synth_set` only when the rounded hz changed. At `t >= ms` (ms > 0) the note gets `ga_synth_release` and the slot frees. A held sfx (`ms` 0) with `hz_end` set slides for... nothing: `hz_end` is ignored when `ms` is 0 (document it).
- **Thread:** `pthread_create` (in the ABI, `sdk/symbols.txt:325`) at `game_open`, joined at `game_close` (a stop flag). Loop: lock, `gaudio_step(now)`, unlock, `nanosleep` 5 ms. Stack 4 KB (h3 raises it for decoding). Releases every live sfx at `game_close`.
- **Priority:** all sfx `ACE_SYNTH_HIGH`.
- **Tutorial:** `doc/game/tutorial.md` gets "Step 6: sound": a catch plays a short square blip sliding up (e.g. 660→1320 Hz, 60 ms), a miss a triangle sliding down (440→110 Hz, 300 ms); the final source (checked by `make examples-test`) includes it.

## Steps

1. `game_audio_backend.h`, `game_audio_ace.c`, `game_audio.c`, `game_sfx.c`; the API block in `game.h`; `game_open`/`game_close` start and stop the thread.
2. Host tests: `sdk/game/test/test_game_audio.c` + `test/fake_audio.c`, wired in `test/host.mk` beside `test_game` (`test/host.mk:299`).
3. `programs/tests/gametest/`: a `sound` mode (or checks in the default run): `game_beep` 0; `game_sfx_play` of a 200 ms slide returns >= 0; a bad wave -1/EINVAL; 17 held sfx: the 17th still >= 0 (stealing) or -1/EBUSY, either logged; stop all. `test/board/game.t` stanza for it.
4. Docs (read `.claude/DOCUMENTATION.md`): new page `doc/game/audio.md` (the Sound API so far, slides, priorities, the thread, pause); `doc/game/game-h.md` lists the new calls; `doc/game/README.md` page list; tutorial Step 6.
5. `.claude/modules/apps/game.md` Code map: the new files. `.claude/COVERAGE.md`: `game.t` sound stanza; "listening to game sound" under checks by hand.
6. `make test`, `make examples-test`, `BOARD_TEST_ARGS="game" make board-test`. TASKS.md: h1 done; delete this plan in the same commit.

## Tests

- Host: `game_sfx_play` with each bad field → EINVAL, nothing sent; a no-slide sfx: one `ga_synth_play` at HIGH with the hz and level, release at `ms`, not before; a zero env passes NULL; a slide 440→880 over 100 ms: hz at 50 ms is ~622 (exponential, ±1 Hz), at 100 ms released; `hz_end` with `ms` 0: no set calls; `game_sfx_set` stops the slide and sends the new hz/level; stop on a stale/finished handle: no call; the fake returns ESTALE on set → the slot frees and the handle goes stale; 16 slots full → the 17th play -1/EBUSY; `game_audio_pause(true)` releases all; `game_close` releases all; calls before `game_open` → EBADF.
- Board: `game.t` sound stanza (step 3). By hand: hear the tutorial's catch and miss.

## Open

- Nothing provisional.
