# Plan: Drop, a falling-blocks game (9.4e2)

After 9.4e1 ([`games-snake.md`](games-snake.md)): it uses `programs/games/common/` and `games.t`.

## Goal

`/sys/games/drop`: an original falling-blocks puzzle. Pieces of four squares fall into a well; full rows clear.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)". Not a clone of any named game: use our own name, piece colors and screen layout, with no ghost piece and no hold. What the code needs:

- `drop_rules.[ch]`:
  - **Well and pieces:** a 10x20 well and the 7 four-square shapes (I, O, T, S, Z, J, L), each a 4x4 bitmask with 4 rotations.
  - **Order:** pieces come from a shuffled bag of 7 (seeded xorshift32), and the next piece is known.
  - **Spawn:** a piece appears at the top middle. If it overlaps at once, the game is over.
  - **Moves:** `drop_move(dx)` and `drop_rotate()` (clockwise). If a rotation overlaps, it tries dx = -1, then +1, then gives up.
  - **Falling:** `drop_soft()` moves down 1 and scores 1. `drop_hard()` falls to the bottom, scores 2 per row fallen, and locks.
  - **Gravity:** `drop_tick()` is called each fixed step and moves the piece down once every G steps. The piece locks when it can't move down at gravity time.
  - **Scoring:** lines cleared at once score 100/300/500/800 × level. The level starts at 1 and goes up every 10 lines. G is 48 at level 1, minus 4 per level, down to 4.
- `drop.c`:
  - **Window:** "Drop". The well is drawn in 11-pixel cells (110x220) at x 105, y 10. The right side shows the next piece, score, lines, level and best; the left side the keys.
  - **Look:** each piece kind has its own color (our choice from the 16) and a one-pixel lighter edge. That is one 11x11 pixmap per color.
  - **Keys:** Left/Right move, Up rotates, Down soft-drops (held: every 3 steps, since `game_key_down` gives the hold and the card sends no repeat), Space hard-drops. Left/Right held repeat after 12 steps, then every 3. P pauses, F2 starts a new game, Esc quits. Focus loss pauses.
  - **Game over:** shown in the well; `scores_put("drop", score, false)`.
  - **Usage and errors:** as Snake (`usage: drop`, exit 2; no WM, exit 1).

- **Sound** (Settled: `modules/apps/games.md`, "Games: sound (9.4e)"; API in `doc/game/audio.md`.): `drop_rules` reports events per step (a bitmask: moved, rotated, locked, lines cleared and how many, level up, game over). `drop.c` plays: move a short square tick (very low level), rotate a slightly higher tick, lock a low thud (triangle), 1-3 lines a rising arpeggio (3 quick sfx), 4 lines a bigger chord, level up a short jingle, game over a falling slide and the tune stops. An original looping 3-voice tune (melody, bass, noise drums) speeds up per level (restarted with a higher `t`); no existing melody (no Korobeiniki). M mutes (`common/sound.h`).

## Steps

1. `programs/games/drop/drop_rules.[ch]`, `drop.c`; `program_sources_drop` in `kernel/main/rom.cmake` (as snake's).
2. Host tests `programs/games/drop/test/test_drop.c` in `make test`.
3. `start.menu` `[Games]`: `Drop = /sys/games/drop`.
4. `games.t`: a stanza for drop (window "Drop" in `wm list`, gone when killed).
5. Docs: `doc/user/apps/games/drop.md` (rules, scoring, keys, screenshot); the games README's list.
6. `modules/apps/games.md` Code map; `COVERAGE.md` for the new stanza.
7. `make test`, `BOARD_TEST_ARGS="games" make board-test`; TASKS.md e2 done; delete this plan.

## Tests

- Host:
  - Pieces: same seed, same order, and every 7 pieces hold each shape once.
  - Movement: a move stops at a wall and at locked cells.
  - Rotation: works in the open; next to the left wall it kicks +1; with no room either side it does nothing.
  - I piece: rotates at the right wall.
  - Gravity: a piece falls every G ticks and locks when it lands.
  - Line clears: 1, 2, 3 and 4 lines score as listed at level 1 and level 2; rows above move down.
  - Hard drop: scores 2 per row.
  - Levels: level 2 at 10 lines, and the G it gives.
  - Game over: when a spawn overlaps.
- Board: the `games.t` stanza. By hand: the feel of the key repeat and soft drop.

- Sound: host tests that the rules report each event once (a clear of 4 reports 4; a lock that also ends the game reports both). By hand: listen.

## Open

- The repeat delays (12/3 steps) and the gravity table are first guesses; adjust them by hand on the board.
