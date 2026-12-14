# Plan: Solitaire program (9.4e5b)

After 9.4e5a ([`games-solitaire-rules.md`](games-solitaire-rules.md), the engine `klondike.h`) and 9.4e1 (`common/`, `games.t`).

## Goal

`/sys/games/solitaire`: Klondike in a game window on `klondike.h`. Mouse play: drag, double-click to a foundation, click the stock. Plus undo, auto-complete and a timer.

## Decisions

Settled: `modules/apps/games.md`, "Games (9.4e)". What the code needs:

- **Layout** (320x240, background green, palette color 2 or the closest):
  - Cards are 35x50 with 10 px between columns: 7 columns × 45 = 315, so x0 = 3. Top row y 14: stock (column 0), waste (column 1, in draw 3 the last up-to-3 fanned 10 px right), foundations in columns 3-6.
  - Tableau from y 70: face-down cards overlap by 4 px and face-up by 12 px. If a column would pass y 239, its face-up step shrinks to fit (at least 6 px).
  - Status line y 0-12: time m:ss, moves, best time, "F2 new  Ctrl+Z undo".
- **Cards:**
  - Face up: a white rounded rect (`game_rect` + corner pixels), the rank as text (font 4, tiny5 6x9) top-left, a suit sprite (7x7 pixmap) beside it, and a large suit sprite (11x11) in the middle. Red suits use palette red, black suits black.
  - Back: a blue rect with a pattern pixmap (one 35x50 image).
  - Empty piles: a dark outline; the foundation outlines show the "A".
- **Mouse:**
  - Press on a face-up card picks it and the cards above it if `kl_can_move` allows them to move together. The drag shows them under the pointer (the original spot left empty, and the screen redrawn every frame). On release, the target pile is the pile whose card rect overlaps the dragged top card most. `kl_move`, or the cards snap back.
  - Click (press+release without moving 3 px) on the stock calls `kl_draw`.
  - A double click (the card's double-click flag, if 9.17a's `game_event` carries it; otherwise two clicks within 400 ms on the same card, timed with `game_ticks`) calls `kl_to_foundation`.
  - The pointer needs `game_open`'s mouse motion on (9.17a turns it on).
- **Keys:** Ctrl+Z undo, F2 new game (new seed from `game_ticks`), Esc quits. No pause (not real-time): the timer stops while the window is unfocused.
- **Auto-complete:** when `kl_can_autocomplete`, one `kl_autostep` every 6 steps. On the win: "You won in m:ss", `scores_put("solitaire", seconds, true)`, "New best!".
- **Command line:** `solitaire [-3] [-s seed]`. `-s` is for the board test and bug reports. A bad argument prints `usage: solitaire [-3] [-s seed]` and exits 2; no WM exits 1.
- **Frame rate:** at most ~60 face-up cards are drawn per frame. Set `game_set_fps(30)` if gamedemo's measurements (9.17a's module Open) show 60 is out of reach.

- **Sound** (Settled: `modules/apps/games.md`, "Games: sound (9.4e)"; API in `doc/game/audio.md`.): a short noise click on every card placed (move, flip, deal from stock), a softer click when an illegal drop returns the card, a quiet rising blip per card reaching a foundation (double-click or auto-complete), and an original win tune (MML, not looping) when the game is won. No background tune. M mutes (`common/sound.h`).

## Steps

1. `programs/games/solitaire/solitaire.c` (and `sol_layout.[ch]` if the layout math, meaning pile rects and hit-testing, is worth host-testing apart: it is; pure functions from pile/index to rect and from a point to pile/index). Remove `games/solitaire` from `rom_skip` (put there by e5a). `program_sources_solitaire` in `rom.cmake`.
2. Host tests `programs/games/solitaire/test/test_layout.c` in `make test`.
3. `start.menu` `[Games]`: `Solitaire = /sys/games/solitaire`.
4. `games.t`: the stanza for "Solitaire" (with `-s 1`), and `solitaire -x` exits 2.
5. Docs: `doc/user/apps/games/solitaire.md` (rules, mouse and keys, draw 3, the timer and best time, screenshot); the games README's list.
6. Code map in `modules/apps/games.md`; `COVERAGE.md`.
7. `make test`, `BOARD_TEST_ARGS="games" make board-test`; TASKS.md e5b done (and 9.4e done when every subtask is); delete this plan.

## Tests

- Host (layout):
  - Pile rects: each pile's rect from the constants.
  - Hit-testing: a point on a covered card's visible 12 px strip hits that card; a point below a column's last card hits nothing; the stock and the waste.
  - Squeezing: a 19-card column shrinks its step so the last card ends by y 239.
  - Drops: the most-overlapping target is chosen.
- Board: the `games.t` stanza. By hand: drag feel, double-click, undo, draw 3, a won game (try `-s` seeds until an easy one), flicker while dragging (no back buffer until 9.17f).

- Sound: by hand: clicks on moves, the win tune.

## Open

- The palette indexes for green, red and blue are picked from the system's default theme by DEVELOP; they are noted in the page.
