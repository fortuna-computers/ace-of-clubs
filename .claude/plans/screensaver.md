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

## 9.29b: the WM runs the saver

- New `programs/wm/wm/wm_saver.[ch]`, plain C, host-tested (`programs/wm/wm/test/`, as
  `test_wm_lend.c` does). It holds the state and the rules, not the I/O:
  ```c
  typedef struct {
      char name[32];        // wm.screensaver; "" or "none" = off
      long idle_ms;         // wm.screensaver_minutes * 60000; 0 = off
      long last_input;      // ms
      int pid;              // the running saver, -1 when none
      bool tried;           // a start failed during this idle stretch
  } wm_saver_state;
  void wm_saver_input(wm_saver_state *s, long now);       // any key/mouse event; also the retake's end
  bool wm_saver_due(const wm_saver_state *s, long now, bool card_lent);
  int  wm_saver_timeout(const wm_saver_state *s, long now); // ms until due, -1 none
  void wm_saver_started(wm_saver_state *s, int pid);       // pid < 0: tried = true
  void wm_saver_ended(wm_saver_state *s, int pid, long now);
  ```
  `wm_saver_input` also clears `tried`.
- `wm.c`:
  - Call `wm_saver_input` in `keyboard()` and `mouse()`, or once in `handle_event` for the
    input event types (`wm.c:464, 570, 640`; pick the one that catches wheel too), and when
    a retake completes.
  - Fold `wm_saver_timeout` into the poll timeout like `wm_lend_timeout` (`wm.c:842`).
  - When `wm_saver_due(&saver, now, lend.kind != WM_LEND_NONE)`, start the saver.
- Reading the keys: where the theme is reloaded (`wm_theme_reload_now`, `wm.c:283`, and at
  start). Parse `wm.screensaver_minutes` with a bad value logged and treated as the default
  10; 0 means off. Changing the keys resets `last_input` to now.
- Start: the path is `/sd/scrsavers/<name>` when `stat` finds it, else
  `/sys/scrsavers/<name>`. `wm_start.c`'s `launch()` (`wm_start.c:98`) shows a "couldn't
  start" dialog, so add a quiet variant (a `bool quiet` parameter or a small
  `start_launch_quiet`) that only logs. Keep the pid in `launched[]` so Quit GUI ends a
  running saver like any other program. Log `screensaver: started pid N: PATH` and, on
  failure, `screensaver: couldn't start PATH: why`. Reject a name containing `/` or `..`
  with a log line.
- End: where `wm_start.c` reaps children (`forget()`), tell `wm_saver_ended` when the pid
  is the saver's. The lend retake brings the desktop back on its own.
- Tests:
  - Host tests (`test_wm_saver.c`): not due before the time; due at it; never due while
    lent or while running; input restarts the count; a failed start isn't retried until
    the next input; minutes 0 and name `none` are never due; the timeout math.
  - Board test: add to `scrsaver.t`. `config set wm.screensaver_minutes 1`, start the WM
    with its log in a file (as `games.t`), wait 70 s with no input, then check that
    `wm.log` has `screensaver: started` and that `wm list` shows "Starfield". Kill the WM
    and run `config unset wm.screensaver_minutes`. Raise `% timeout` accordingly. Also check
    that a `wm.screensaver` naming a missing file logs `couldn't start` with no window.
- Docs: `doc/user/configuration.md` (the two keys, in the `[wm]` list),
  `doc/user/apps/gui/wm.md` (idle and the saver, one short section),
  `doc/user/apps/gui/screensaver.md` (the keys). Code map: add `wm_saver.[ch]` to
  `modules/apps/gui.md`.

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
