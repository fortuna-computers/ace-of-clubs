# Plan: game library tutorial (9.17b)

## Goal

A tutorial page that teaches `game.h` by building a small game, "Catch", in 5 steps, with the finished program as a checked example. Docs and the example checker only; no library change. After 9.17a.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Tutorial). What the work needs beyond it:

- The game: a paddle (a filled rect, 40x6, color 15) at the bottom, moved by the Left/Right arrows while held (`game_key_down`, 3 px per step); stars (a filled circle r 3, color 14) fall from a random x at 1-3 px per step, at most 8 at once, a new one every 40 steps; caught: score + 1; missed: lives - 1 (3 lives); score and lives drawn with `game_text` (font 0) at the top; 0 lives: "GAME OVER - Enter to restart"; Esc or the close box quits.
- Steps of the page (each a short code fragment, ` ```c fragment `, plus what it teaches):
  1. Open a window and run an empty loop (`game_open`, `game_callbacks`, `game_run`, `game_close`): the fixed step and why `update` and `draw` are separate.
  2. Draw the paddle and move it (`game_clear`, `game_rect`, `game_key_down`): commands, not pixels; redraw everything each frame.
  3. Falling stars (an array of structs, `rand`), catching them (rectangle/point test).
  4. Score, lives and game over (`game_text`, the `event` callback for Enter and Esc, `GAME_EV_QUIT`).
  5. A sprite instead of the circle: build a 8x8 FVB in memory and `game_image_upload`, draw with `game_image`; why images live in card slots (and are re-uploaded after LOST for you).
- The whole program at the end, under an "Example" heading as a ` ```c ` block, so `make examples-test` compiles it.
- `test/examples/check.py`: an `#include <game.h>` block links `$(ACE_GAME)` (next to the `ui.h` and `wm_client.h` cases, `test/examples/check.py:96-100`).

## Steps

1. Write `doc/game/tutorial.md` (follow `.claude/DOCUMENTATION.md`, "Kinds of page" and "Examples"); link it from `doc/game/README.md`'s page list and `doc/README.md`'s tree.
2. `check.py`: the `game.h` case.
3. Build the final program with the SDK (`sdk/README.md`, as a user would), copy it to `/sd` and run it under the WM by hand; fix the page if anything differs.
4. A screenshot of the finished game in the page if the WM is running (`kernel/tools/screenshot.py -w`), in `doc/game/img/`.
5. TASKS.md: 9.17b done; delete this plan in the same commit.

## Tests

- `make examples-test` passes with the new block (and fails if the block is broken: try once by hand).
- By hand: the game plays as described (paddle, stars, score, game over, restart, Esc).

## Open

- None.
