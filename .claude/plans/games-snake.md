# Plan: games folder and Snake (9.4e1)

First of the 9.4e series. Needs 9.17a (`sdk/game/`, plan `game-core.md`), 9.17h1 and 9.17h2 (game sound, [`game-sfx.md`](game-sfx.md), [`game-mml.md`](game-mml.md)) developed first: check that `sdk/game/game.h` exists and declares `game_music_mml` before starting.

## Goal

The `programs/games/` folder in `/sys/games/`, its shared code (`common/`: text sprites to FVB, high scores, key codes), the Start menu's `[Games]` submenu, the board test `games.t`, the user docs' games part, the module file's Code map, and the first game: `snake`.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)". Read it first. What the code needs beyond it:

- **Build** (`kernel/main/rom.cmake`):
  - add `games` to `rom_subdirs` (`rom.cmake:180`);
  - skip `games/common`: `rom_skip` is checked only at the top level (`rom.cmake:198`), so extend the check to compare `${dir_prefix}${name}` too and add `games/common` to `rom_skip`;
  - `set(GAMES_COMMON ${rom_dir}/games/common/pixmap.c ${rom_dir}/games/common/scores.c)` and `set(program_sources_snake ${ACE_GAME} ${GAMES_COMMON})`. The variable is keyed by the base name (`rom.cmake:92-95`), and the include path needs `programs/games/common` (see how `ACE_UI` adds its include dir).
- **`common/pixmap.h`:**

```c
// Turns a text sprite into an FVB image (uncompressed, format 0).
// rows: h strings of w chars each; '.' is transparent, '0'-'9' 'a'-'f' are
// palette colors 0-15. The transparent index is the first color the sprite
// does not use (none: EINVAL if a '.' is present). Returns a malloc'd buffer
// (*n its size), or NULL and errno (EINVAL: rows of unequal length, a bad
// char, w or h 0; ENOMEM). Logs "pixmap: row R: ..." on EINVAL.
uint8_t *pixmap_fvb(const char *const *rows, int h, size_t *n);
// Same, uploaded with game_image_upload; the slot, or -1 and errno.
int pixmap_load(const char *const *rows, int h);
```

  The FVB header is 9 bytes ("FB", version, width, height, transparent, format: card `doc/modules/images.md`). Take the version byte from `kernel/tools/screenshot.py` or the card's `fvb-convert` (`~/prj/fortuna-graphics-card`).
- **`common/scores.h`:**

```c
// Best scores in $HOME/.scores, lines "name value". Missing file: 0.
long scores_get(const char *game);
// Writes value if it beats the stored one (higher, or lower when
// lower_is_better). Returns 1 if it did (a new best), 0 if not, -1 and errno
// on a write error (logged "scores: <path>: <strerror>").
int scores_put(const char *game, long value, bool lower_is_better);
```

  The file is rewritten whole (read all lines, replace or append, write to `.scores.tmp`, rename). Unknown lines are kept. Without `$HOME`, use `/sd/home`.
- **`common/keys.h`:** the HID codes the games use: Esc 0x29, Enter 0x28, Space 0x2C, P 0x13, M 0x10, Z 0x1D, F2 0x3B, Right 0x4F, Left 0x50, Down 0x51, Up 0x52. If 9.17a's `game.h` already defines `KEY_*`, use those and don't add this file.
- **Snake** (`programs/games/snake/`):
  - `snake_rules.[ch]`: grid 20x14 cells. Snake starts with length 3 in the middle, heading right. One apple, placed on a free cell at random (an xorshift32 seeded by the caller). `snake_turn(dir)` queues at most 2 turns per tick, and a turn into the opposite direction is ignored. `snake_tick()` moves one cell; on an apple it grows by 1 and the score is the length; on the wall or its own body (the tail cell it leaves this tick counts as free) it dies. The tick period starts at 8 fixed steps (60 fps) and drops by 1 every 5 apples, down to 3. A full board is a win.
  - `snake.c`: window "Snake", status line at y 0-15 (length, best, "Paused"), grid at y 16-239 (16-pixel cells, 320x224). Sprites (`pixmap_load`): head (4 directions with the `game_image_ex` flip/rotate bits), body, apple. `game_clear` and a full redraw each frame. Keys: arrows; P pause; F2 new game; Esc quits. Focus loss pauses. On death: "Game over: F2 to play again"; `scores_put("snake", length, false)` and "New best!" if it returns 1.
  - Usage: `snake`; any argument prints `usage: snake` and exits 2. Outside the WM: `snake: can't reach the window manager: <strerror>`, exit 1 (same as `wificonf`).

- **Sound** (Settled: `modules/apps/games.md`, "Games: sound (9.4e)"; API in `doc/game/audio.md`.):
  - `common/sound.[ch]`, compiled into every game with the rest of `GAMES_COMMON`:
    ```c
    void snd_sfx(const game_sfx *s);   // game_sfx_play unless muted; errors logged once, then ignored
    void snd_tune(const char *mml);    // game_music_mml(mml, true); a parse error is logged (a bug)
    void snd_toggle_mute(void);        // the M key: flips the mute, game_audio_pause(muted)
    void snd_pause(bool paused);       // P and focus loss: game_audio_pause(paused || muted)
    bool snd_muted(void);
    ```
  - `snake_tick()` reports what happened (return `SNAKE_MOVED/ATE/DIED/WON`), so the rules stay pure. `snake.c` plays: on ATE a square blip sliding up (e.g. 520→1040 Hz, 50 ms), on DIED a triangle sliding down (400→80 Hz, 600 ms) and the tune stops, on WON a short jingle (an MML tune, not looping). A looping original 2-voice tune (8-16 bars, written by DEVELOP; no existing melody) plays during play and restarts on F2. M mutes; the status line shows "Muted".

## Steps

1. Build changes (above); `programs/games/common/` files.
2. `programs/games/snake/snake_rules.[ch]`, `snake.c`.
3. Host tests, wired into `make test` (pattern: `programs/wificonf/test/test_wificonf.c` in `kernel/Makefile`): `programs/games/common/test/test_common.c` (pixmap, scores, and sound's mute logic over the fake audio backend, with `$HOME` set to a temp dir) and `programs/games/snake/test/test_snake.c`.
4. `programs/etc/start.menu`: a `[Games]` section, `Snake = /sys/games/snake`.
5. `test/board/games.t` (pattern `test/board/wificonf.t`): usage exit 2; no WM exit 1; start the WM; spawn `/sys/games/snake`, `wm list` shows a window titled "Snake", kill it, 0 windows; stop the WM; `grep -ci 'refused\|error' wm.log` is 0. Add it to `test/board/README.md`'s table and `.claude/COVERAGE.md`, with "playing the games" under the checks by hand.
6. Docs (read `.claude/DOCUMENTATION.md` first): `doc/user/apps/games/README.md` (what the games are, where in the Start menu, the common keys including M for mute, `$HOME/.scores`) and `doc/user/apps/games/snake.md` (rules, keys, a screenshot with `kernel/tools/screenshot.py -w` when the WM runs). List the folder in `doc/user/apps/README.md` and in `doc/README.md`'s tree.
7. `.claude/modules/apps/games.md`: the Code map (common files, snake files, `games.t`); the module index row in `design.md` already exists.
8. `make test`, then `BOARD_TEST_ARGS="games" make board-test` (`TEST.lock`). TASKS.md: mark e1 done; delete this plan in the same commit.

## Tests

- Host, pixmap: a 2x2 sprite's FVB bytes (header and packed nibbles); odd width pads the row; `.` takes the first unused index; 16 colors plus `.` gives EINVAL; unequal rows give EINVAL.
- Host, scores: missing file gives 0; put then get; a lower value doesn't replace a higher (and the reverse with lower_is_better); other games' lines are kept.
- Host, snake: same seed, same apples; moving right 3 ticks; a reversal is ignored; two turns queued in one tick both apply; eating grows; the wall kills; the body kills, and moving into the cell the tail just left does not; the tick period after 5 and 25 apples; apples never land on the snake.
- Board: `games.t` (step 5). By hand: play, pause, focus loss, a new best.

- Sound: host test that `snake_tick` returns ATE/DIED/WON at the right ticks; the tune string parses (through `sdk/game/test/fake_audio.c`, or the MML parser directly). Board: nothing new (gametest covers the API). By hand: hear eat/death, M mutes, P silences, focus loss silences.

## Open

- Nothing provisional.
