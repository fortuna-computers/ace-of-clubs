# Plan: Lander (9.4e3)

After 9.4e1 ([`games-snake.md`](games-snake.md)): it uses `programs/games/common/` and `games.t`.

## Goal

`/sys/games/lander`: land a ship on a flat pad over rough terrain, with gravity, thrust and limited fuel.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)". What the code needs:

- `lander_rules.[ch]`, all in floats, one fixed step = 1/60 s:
  - **Terrain:** a polyline of 33 points across the 320-pixel width (every 10 pixels), y between 120 and 230, a seeded random walk. There are 2 flat pads, each 3 segments (30 px) wide: one ×2 and one narrower ×5 (2 segments), not overlapping.
  - **Ship:** starts at (40, 30) with vx 0.5 px/step, angle 0 (up) and fuel 1000.
  - **Physics:** gravity adds 0.02 px/step² to vy. Thrust (Up held) adds 0.05 px/step² along the angle and burns 1 fuel per step. With no fuel there is no thrust.
  - **Rotation:** Left/Right turn by 15° steps, one step per press (at most 90° either way).
  - **Leaving the field:** past the left or right edge wraps around; above the top is allowed.
  - **Contact:** the ship's bottom corners (rotated) touching the terrain ends the round. It is a landing if both corners are on one pad, angle 0, |vy| < 0.6 and |vx| < 0.3; otherwise a crash. The tests can set the state directly.
  - **Scoring:** a landing scores (50 + remaining fuel / 10) × the pad's multiplier. A round needs a new terrain.
  - **Game:** 3 ships per game. The score adds up; a crash costs a ship, a landing doesn't.
- `lander.c`:
  - **Window:** "Lander". Terrain with `game_poly` (filled, dark) and a lighter `game_line` outline. Pads are drawn as bright lines with "x2"/"x5" under them.
  - **Ship:** a 5-point polygon rotated in code (the card turns images only by 90°: card `protocol.md`). A flame triangle shows while thrusting.
  - **Status line:** score, fuel, ships, vx and vy (green when inside the landing limits, red outside).
  - **Results:** a crash shows a few `game_line` debris for one second. "Landed! +N" or "Crashed", then Space for the next round.
  - **Keys:** P pauses, F2 starts a new game, Esc quits. Focus loss pauses.
  - **End:** game over at 0 ships; `scores_put("lander", score, false)`.
  - **Usage and errors:** as Snake.

- **Sound** (Settled: `modules/apps/games.md`, "Games: sound (9.4e)"; API in `doc/game/audio.md`.): thrust is a held noise sfx (`ms` 0) started when thrust starts and stopped when it ends; its pitch and level follow the throttle with `game_sfx_set` each step (only when they change). Landing (the rules report landed and the pad's ×): a jingle, longer on ×5; crash: a noise slide down with a long release; low fuel: `game_beep` once at 20 %. No background tune (silence and thrust are the mood). M mutes (`common/sound.h`); pause, focus loss and game over stop the thrust note.

## Steps

1. `programs/games/lander/lander_rules.[ch]`, `lander.c`; `program_sources_lander` in `rom.cmake`.
2. Host tests `programs/games/lander/test/test_lander.c` in `make test`.
3. `start.menu` `[Games]`: `Lander = /sys/games/lander`.
4. `games.t` stanza for "Lander".
5. Docs: `doc/user/apps/games/lander.md` (goal, limits shown in green/red, scoring, keys, screenshot); the games README's list.
6. Code map in `modules/apps/games.md`; `COVERAGE.md`.
7. `make test`, `BOARD_TEST_ARGS="games" make board-test`; TASKS.md e3 done; delete this plan.

## Tests

- Host:
  - Terrain: same seed, same terrain. Points stay in range. Two flat pads that don't overlap, of the stated widths.
  - Free fall: after N steps vy = 0.02·N.
  - Thrust: straight up cancels gravity and more, and burns fuel. No thrust at 0 fuel.
  - Rotation: 15° per press, stops at ±90°.
  - Edges: wrap at the right edge.
  - Contact: a soft upright touchdown on the ×5 pad scores (50 + fuel/10) × 5. Too fast is a crash, and so is tilted 15°. Off a pad is a crash, and so is half on a pad.
  - Game over: after 3 crashes.
- Board: the `games.t` stanza. By hand: whether the constants feel right.

- Sound: host tests that the rules report landed/crashed once, with the pad factor. By hand: thrust follows the key, landing and crash sounds, no stuck thrust note after pause or Esc.

## Open

- The physics constants are first guesses: tune them by hand and record the final ones in the page.
