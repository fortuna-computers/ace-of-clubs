# Plan: 9.5e4 IDE Play, Stop and the output pane

## Goal
▶ Play (F5) runs the project with `/sys/lua` on a pty shown in an output pane under the
tabs; ■ Stop (Shift+F5) ends it; F4 jumps to the error. One layer (the program), one tested
commit. Effort M. **Needs developed:** 9.5e3 (projects), 9.3a (`ui_term`, done).

## Decisions
See `modules/apps/ide.md`, Decisions, "IDE (9.5)". What the code needs beyond it:
- File: `programs/ide/ide_run.c` (the run: pty, spawn, output, stop, end); `ide.c` gains
  the output pane and the Run menu.
- Layout: the right pane of the main split becomes a `UI_SPLIT_TOP_BOTTOM` split, fixed pane
  1 (the output), `[ide] output_height` (default 120 px, min 48), hidden until the first Play;
  View > Output (Ctrl+J) shows/hides it; `UI_CHANGED` on that split saves the height.
- The output pane: a `ui_term` (`ui_term_new`, size in cells from the pane's pixels with
  `ui_term_pixels`, resized on `UI_SPLIT_LAYOUT` with `TIOCSWINSZ` on the master, as
  `programs/term/term.c:200`).
- What runs: `main` from the project (`.project` or `main.lua`); when that file doesn't exist,
  the current tab's file if it is `.lua`; else an error box "Nothing to run: <main> not
  found". argv = `/sys/lua` (or `[ide] lua`), the main path relative to the project folder,
  then `args` split on blanks. cwd = the project folder (`posix_spawn` has no chdir here:
  `chdir` in the IDE around the spawn and back, or spawn through `posix_spawn_file_actions_
  addchdir` if `sdk/symbols.txt` has it; check).
- Spawn as `programs/term/term.c:95-115`: `openpty`, the slave dup'ed onto 0/1/2, its own
  process group, `TERM=xterm-16color` in the environment; the master watched with
  `ui_watch_fd(master, POLLIN, ...)` (`term.c:352`); each read goes to `ui_term_write` and
  `ide_errscan_feed`. Keys typed in the pane go to the master (the widget's input event, as
  `term.c`'s `on_input`).
- Before the run: `[ide] save_before_run` (default 1) saves every modified tab (an error
  stops the run); `[ide] clear_output` (default 1) clears the pane and its scrollback,
  else a blank line; then `▶ main.lua` in a dim color as a header line (written into the
  terminal as text with an SGR color).
- End (read gives 0 or EIO, as `term.c:157-166`): `waitpid`, print `[exited N]` (or
  `[stopped]` after Stop), unwatch and close the master, buttons back (Play on, Stop off).
  If `ide_errscan_result` has a location and the exit code is not 0: the status bar shows
  "Error: main.lua:3" and Go to Error is enabled.
- Stop: close the master (hang-up), start a 2-s `ui_timer`; if the child hasn't been reaped
  when it fires, `kill(pid, SIGHUP)` (as `term.c:144`; `kill` ends the process with any
  signal: `doc/developer/posix/signal.md`). Never block the loop (no sleeping wait as in
  `term.c`'s `hang_up`).
- Play while running: "The program is still running. Restart it?" Yes/No; Yes = Stop, then
  Play when it has ended.
- Go to Error (F4): open the path (relative to the project folder; absolute kept) in a tab,
  cursor to the line (`ui_code_set_cursor`), focus the editor. A path outside the project
  opens too.
- Closing the project or the IDE while running: Stop first (no question).

## Steps
1. `ide_run.c` and the pane; the Run menu (Play F5, Stop Shift+F5, Go to Error F4) and the
   toolbar buttons enabled; build: add `${ACE_UI_TERM}` (deduplicated).
2. Tests:
   - Host: nothing new beyond the scanner (9.5e1); if an argv builder is split out
     (`ide_run_argv(main, args, out)`), test the blank splitting there.
   - Board (`ide.t`): limited without input. If the program grows a test hook cheaply (e.g.
     `ide --run <folder>`: open and press Play at start, exit when the run ends, printing
     the output pane's exit line on stdout), use it: a project whose `main.lua` prints
     "hi" and exits 3 → `[exited 3]` and "hi"; one with `error("boom")` → the scanner's
     `main.lua:1`. Otherwise by hand only. Ask Andre before adding a hook flag to a user
     program if it isn't obviously cheap.
   - By hand (`COVERAGE.md`): Play, output, `io.read` typing, Ctrl-C in the pane, Stop on
     `while true do end`, Restart, F4 on an error in a second file, the pane's height kept.
3. Docs (same commit): `doc/user/apps/gui/ide.md` "Running" (what runs, the pane, keys,
   errors); `ide.md` Code map: `ide_run.c`. Delete this plan; mark 9.5e4 done in `TASKS.md`.

## Open
- stdout and stderr are merged (Andre: fine, like any terminal).
