# Plan: screen saver (task 9.29)

Goal: after some minutes with no keyboard or mouse input, the window manager runs a
screen saver program, which draws a starfield full screen until the next input. A
Settings page picks the saver and the delay.

Decisions: `.claude/modules/apps/gui.md`, DECISIONS "Screen saver (9.29)". Below is only
what the code needs and that entry lacks.

Three subtasks, each one commit, in order: 9.29a (program), 9.29b (WM), 9.29c (Settings).
Each is Effort S and suits Sonnet.

## 9.29a: the `starfield` program

- Source: `programs/scrsavers/starfield/starfield.c`, and `starfield_sky.[ch]` for the star
  model (plain C, host-tested). Build it like the games: in `kernel/main/rom.cmake`,
  `program_sources_starfield ${ACE_GAME_ONLY}` and `program_uses_starfield wm`
  (`rom.cmake:168` is the pattern for snake). Add `scrsavers` to `rom_subdirs`
  (`rom.cmake:353`), so the program is `/sys/scrsavers/starfield`. Check how the ROM build
  maps `programs/<dir>/<name>` to its folder (the games under `programs/games/` land in
  `/sys/games/`), and follow it.
- `game_open("Starfield", GAME_FULLSCREEN)` (`sdk/game/game.h:32`). Under the WM, the game
  library creates a window, waits up to 1 s for its focus and then asks to borrow the card
  (`sdk/game/game_backend_wm.c:100-117`). With no WM it opens the card directly, which is
  fine too.
- Model (`starfield_sky`): `STARS 200`. A star has x and y in [-1, 1) and z in (0, 1].
  Each update step z shrinks by `speed * dt`, and the star is projected to
  `cx + x/z * 160`, `cy + y/z * 120` on 320x240. A star that leaves the screen or reaches
  z <= 0.02 is reborn at z = 1 with a new random x and y. Use a small LCG with a seed
  argument so the host tests are deterministic. Color by depth: z > 0.66 is dark gray,
  z > 0.33 is light gray, else white. Below z 0.15 it draws as a 2x2 block. Take the
  palette indexes from `sdk/ace.pal` (`doc/developer/formats.md`). Silent.
- Input: ignore every event in the first 500 ms (`game_ticks()`). After that, any
  `GAME_EV_KEY_DOWN`, `MOUSE_DOWN`, `MOUSE_MOVE` or `WHEEL` calls `game_quit()`, and the
  program exits 0. `GAME_EV_QUIT` also ends it.
- Arguments: none. With any argument it prints `usage: starfield` and exits 2, like the
  games (`test/board/games.t`).
- Tests:
  - Host tests (`programs/scrsavers/starfield/test/`, in `make test`): the same seed gives
    the same frame; a star past the edge or near z is reborn at z = 1; the color and size
    thresholds; nothing is ever drawn outside 320x240.
  - Board test `test/board/scrsaver.t` (needs card): usage exits 2. With no WM it takes
    the card directly (full screen needs no WM): spawn it, wait 2 s, check it is still
    running, kill it, and check the sh prompt still works (the card is back in terminal
    mode). Under a WM spawned as `games.t` does it, it opens (`wm list` shows "Starfield")
    and goes away when killed.
- Docs: a new page `doc/user/apps/gui/screensaver.md` (what a saver is, starfield, the
  folders, how a saver ends, how to write one: a full-screen `game.h` program that exits on
  input, plus a note that the WM passes no arguments). Add it to `doc/README.md` and
  `doc/user/apps/gui/README.md`.
- Code map: add the files to `.claude/modules/apps/gui.md`'s Code map under a "Screen
  savers" line, or to `modules/apps/games.md` if that is where game programs are mapped.
  Check which one holds the games, and use the same file.

## 9.29c: the Settings page

- New `programs/wm/settings/page_screensaver.c`. Add it to `pages[]` after
  `page_appearance` (`settings.c:23`). The model has the keys `wm.screensaver` and
  `wm.screensaver_minutes`.
- Widgets:
  - "Screen saver" drop-down: None, then the names in `/sys/scrsavers` and
    `/sd/scrsavers`, merged and sorted, shown with their first letter capitalized. The
    stored value is the file name, and None stores `none`. A file value that is in neither
    folder shows as "Missing (NAME)".
  - "Start after" drop-down: 1, 2, 3, 5, 10, 15, 20, 30, 60 minutes. A file value outside
    the list shows as "Custom (N minutes)". It is disabled when None is picked.
  - **Preview** button: runs the chosen saver now, applied or not, with `posix_spawn` and
    no wait. It is disabled with None. Use the same `/sd`-then-`/sys` lookup as the WM;
    shared code is not worth it for one line, so a duplicate is fine. Errors go to
    `settings_say`.
- `applied`: `wm_theme_reload` (the WM rereads the keys there). Restore defaults unsets
  both keys.
- Text helpers for the list, the capitalized names and the minutes items go into
  `settings_text.[ch]` (host-tested): name listing and merging from two given folders, the
  capitalized label, the minutes index, and the "Custom" text.
- Tests: host tests for those helpers (in `test_settings.c`); `settings.t` adds what its
  smoke test does for the other pages (the page appears in the list, if the test checks
  page names).
- Docs: `doc/user/apps/gui/settings.md` gets a "Screen saver" section and keys. Code map:
  add `page_screensaver.c` to `modules/apps/settings.md`, and its Decisions gets a one-line
  pointer to gui.md's "Screen saver (9.29)".

## Hand checks (add to COVERAGE "Checks by hand")

- The starfield's look and speed on the board, and that the first input ends it with the
  desktop fully back.
- Preview from Settings: the click doesn't end it at once.
- The key that woke the screen doesn't reach the focused window (try in Notepad).

## Open

Nothing for now.
