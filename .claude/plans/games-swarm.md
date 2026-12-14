# Plan: Swarm, an alien shooter (9.4e4)

After 9.4e1 ([`games-snake.md`](games-snake.md)): it uses `programs/games/common/` and `games.t`.

## Goal

`/sys/games/swarm`: an original fixed-screen shooter. A formation of aliens sweeps across and steps down; one at a time breaks off and dives; the player's ship at the bottom shoots up.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)". Not a clone of a named game: the art is our own, there are no bunkers or mystery ship, and the diving attackers make the play different. What the code needs:

- `swarm_rules.[ch]`, integer pixels, one fixed step = 1/60 s:
  - **Formation:** 4 rows × 8 aliens of 16x12, spaced 24x18, starting at y 30. It moves 1 px every S steps sideways and steps down 6 px at either edge. S starts at 4 per wave and goes down by 1 for every 8 aliens killed (minimum 1).
  - **Alien kinds:** 3, one per row group (top 1 row, middle 2, bottom 1), worth 30/20/10. A diver is worth double.
  - **Divers:** every 3 s (seeded random), one bottom-most alien of a random column breaks off and dives along a sine path toward the player's x. It fires once on the way. If it leaves the bottom, it goes back to its slot from the top.
  - **Enemy fire:** besides the diver's shot, a random bottom-most alien fires every 1.5 s. At most 3 enemy shots at once, falling at 2 px/step.
  - **Player:** a ship of 16x10 at y 220 that moves 2 px/step and has one shot on screen at a time (4 px/step up).
  - **Hits:** rectangle overlap. A hit on the player costs a life, clears the shots and gives 1 s of invulnerability.
  - **Game over:** at 0 lives, or when the formation reaches y 205.
  - **Waves:** when the formation is empty, the next wave starts 6 px lower each time (at most 30 px lower).
  - **Lives:** 3 per game, plus one at 5000 points.
- `swarm.c`:
  - **Window:** "Swarm", black background, a few fixed star pixels.
  - **Sprites** (pixmaps, our own design): 3 alien kinds with 2 frames each (they switch every sideways step of the formation), the player, an explosion (shown 10 steps), and the shots, drawn as `game_rect`.
  - **Top line:** score, best, lives, wave.
  - **Keys:** Left/Right held move, Space fires. P pauses, F2 starts a new game, Esc quits. Focus loss pauses.
  - **End:** `scores_put("swarm", score, false)`.
  - **Usage and errors:** as Snake.

- **Sound** (Settled: `modules/apps/games.md`, "Games: sound (9.4e)"; API in `doc/game/audio.md`.): `swarm_rules` reports events per step (player shot, alien hit and kind, diver starts/ends, player hit, formation step, wave cleared, extra life, game over). `swarm.c` plays: shot a fast square slide down, alien hit a noise burst, diver a rising triangle whine while diving (held sfx, stopped when it ends), player hit a long noise slide, extra life a jingle. The formation's beat is one low sfx per sideways step, cycling through 4 bass pitches of our own choosing, so it speeds up by itself as S drops. No background tune. M mutes (`common/sound.h`).

## Steps

1. `programs/games/swarm/swarm_rules.[ch]`, `swarm.c`; `program_sources_swarm` in `rom.cmake`.
2. Host tests `programs/games/swarm/test/test_swarm.c` in `make test`.
3. `start.menu` `[Games]`: `Swarm = /sys/games/swarm`.
4. `games.t` stanza for "Swarm".
5. Docs: `doc/user/apps/games/swarm.md` (goal, points, keys, screenshot); the games README's list.
6. Code map in `modules/apps/games.md`; `COVERAGE.md`.
7. `make test`, `BOARD_TEST_ARGS="games" make board-test`; TASKS.md e4 done; delete this plan.

## Tests

- Host:
  - Formation: steps down and turns at either edge. The speed goes up after 8 kills.
  - Player shots: only one at a time; a shot hitting an alien scores by its row and removes it.
  - Divers: a diver is worth double; the same seed gives the same divers and enemy shots; a diver that leaves the bottom returns to its slot.
  - Enemy shots: never more than 3.
  - Player hits: a hit costs a life, then gives no second hit within 1 s.
  - Game over: at 0 lives, and when the formation reaches y 205.
  - Waves: wave 2 starts 6 px lower. An extra life comes at 5000.
- Board: the `games.t` stanza. By hand: the difficulty curve; the frame rate with ~35 sprites (`game_fps` in a debug corner if it is low).

- Sound: host tests that each event is reported once, and the formation step event's rate follows S. By hand: listen; the beat speeds up as aliens die.

## Open

- The timings (dive and fire intervals, S) are first guesses: tune them by hand.
