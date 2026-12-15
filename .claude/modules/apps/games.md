# Games (`programs/games/`, task 9.4e)

Five small games on the game library ([game.md](game.md), `sdk/game/`), each a program in `/sys/games/<name>`, listed in the Start menu's `[Games]` submenu. Behavior, rules and keys: `doc/user/apps/games/` (written by DEVELOP, starting with 9.4e1).

## Code map

Created by 9.4e1; each later game adds its files.

- `programs/games/common/` (not a program: `rom.cmake` skips it and compiles `GAMES_COMMON` into each game): `pixmap.[ch]` (text sprite to FVB, `pixmap_load`), `scores.[ch]` (`$HOME/.scores`), `sound.[ch]` (mute, pause, sfx and tune wrappers), `keys.h` (P, M, Z, F2 on top of `GAME_KEY_*`), `test/test_common.c` (host, stubs the game library).
- `programs/games/snake/`: `snake_rules.[ch]` (pure rules, `snake_tick` returns MOVED/ATE/DIED/WON), `snake.c` (sprites, drawing, keys, sound, tune), `test/test_snake.c`.
- `programs/games/drop/`: `drop_rules.[ch]` (pure rules; `drop_events` returns what happened, as a bitmask), `drop.c` (sprites made in code, drawing, key repeat in `update`, sound, tune whose tempo follows the level), `test/test_drop.c`.
- `programs/games/lander/`: `lander_rules.[ch]` (pure rules in floats; `lander_tick`, events as a bitmask, `lander_next` for a new round), `lander.c` (terrain and rotated ship polygons, held thrust sound with a throttle ramp, jingles, debris), `test/test_lander.c`.
- `programs/games/swarm/`: `swarm_rules.[ch]` (pure rules in integer pixels; `swarm_tick`, events as a bitmask, one diver at a time in `dv`), `swarm.c` (sprites, drawing, held diver whine, formation beat), `test/test_swarm.c`.
- `programs/games/solitaire/`: `klondike.[ch]` (pure Klondike engine, opaque `klondike`, 9.4e5a), `sol_layout.[ch]` (pile and card rects, hit test, drop target; pure, on an `sl_state` of pile sizes), `solitaire.c` (drag state machine, double click timed with `game_ticks`, clock that runs from the first move while focused, auto-complete one card per 6 updates, card art as text pixmaps, covered cards drawn as strips only), `test/test_klondike.c` (includes the `.c` to build positions), `test/test_layout.c`.
- Build: `kernel/main/rom.cmake` (`games` in `rom_subdirs`, `games/common` in `rom_skip`, `program_sources_snake`); Start menu `programs/etc/start.menu` `[Games]`; host tests in `test/host.mk`; board `test/board/games.t`.

## Decisions

- **2026-12-13, Games (9.4e).** Andre's choices:
  - **Five games**, each one subtask: e1 `snake`, e2 `drop` (falling blocks), e3 `lander`, e4 `swarm` (alien shooter), e5a Klondike rules + e5b `solitaire`. Andre asked for Tetris, Space Invaders and Lunar Lander clones. They are built as original games in those genres, with their own names and art (no trademarked names, no copied piece/alien art or look; Swarm has no bunkers).
  - **Layout:** `programs/games/<name>/` → `/sys/games/<name>` (a `rom_subdirs` folder, like `tests`); shared code in `programs/games/common/`. That folder is not a program: it is compiled into each game through `program_sources_<name>` in `kernel/main/rom.cmake`, and it is not an SDK library (it moves to `sdk/game` if Lua or other games need it).
  - **Art:** text pixel maps in the C source (`.` transparent, `0`-`9` `a`-`f` palette colors 0-15), turned into FVB bytes in memory by `common/pixmap.c` and uploaded with `game_image_upload`. No PNG pipeline, no data files in the ROM disk. Solitaire's card faces are rects, text and small suit sprites.
  - **Code shape:** per game, `<name>_rules.[ch]` holds the pure logic (no `game.h`; randomness from a seed it is given; host-tested in `make test`, like `calc_std`). `<name>.c` draws and maps input on `game.h`.
  - **High scores:** `$HOME/.scores`, one `name value` line per game, through `common/scores.c`. Snake keeps the longest length, Drop and Lander and Swarm the best score, Solitaire the fastest win in seconds. A missing or unwritable file is logged to stderr, and the game plays on.
  - **Common keys:** Esc or the close box quits; P pauses; F2 starts a new game. Every real-time game pauses when its window loses focus.
  - **Per game** (details in the plans, `games-*.md`, then in `doc/`): Snake 16-pixel grid, speeds up every 5 apples; Drop 10x20 well, 7 pieces, next preview, ±1 wall kick, level every 10 lines, no ghost or hold; Lander random terrain with ×2 and ×5 pads, ship polygon rotated in code in 15° steps (the card rotates images only by 90°); Swarm 4x8 formation, one diver at a time, one player shot at a time, 3 lives; Solitaire draw 1 (`-3` for draw 3), unlimited redeals, drag, double-click to foundation, unlimited Ctrl+Z, auto-complete, 35x50 cards.
  - **Tests:** host tests for the rules; on the board `test/board/games.t`, one stanza per game in the `wificonf.t` style (window opens with its title in `wm list`, goes when killed, WM refused nothing); playing is checked by hand.
  - **Docs:** `doc/user/apps/games/` (README with the list and the common keys, one page per game with a screenshot).

- **2026-12-14, Games: sound (9.4e).** Every game has sound through the game library's audio (`game.md`, "Game audio (9.17h)"), synth only (sfx and MML tunes), so games.md's "no data files in the ROM disk" holds. Each game has its own original tune: no folk or arcade melodies (Drop gets no Korobeiniki). New common key **M** mutes/unmutes (not saved), in `common/sound.[ch]`: `snd_sfx` skips while muted, P pause calls `game_audio_pause(true)`, resume `game_audio_pause(muted)`. The rules stay pure: they report events (Snake ate/died, Drop lines cleared, ...) and `<name>.c` plays the sounds. Per game: Snake eat blip, death slide, tune; Drop move tick, rotate, line clear (4 lines: a bigger chord), level-up jingle, tune; Lander held noise thrust following the throttle, landing jingle, crash noise; Swarm shot, hit, player death, a step beat speeding up as the formation shrinks (an sfx per step); Solitaire card-place click, win tune. The games wait for 9.17h1 and h2 too. Andre accepted these as a defaults sheet.

## Open

- None yet.
