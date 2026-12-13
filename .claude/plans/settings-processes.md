# Plan 9.4g2: the Settings app's Processes page

## Goal
A fifth Settings page, **Processes**: the system's memory (internal RAM, PSRAM) and the process
list, refreshed every 2 s, with a Kill button. Program layer only (`programs/settings/`).
Needs 9.4g1 (`ace_mem_info` in `<ace/mem.h>`; `plans/mem-info.md`).

## Decisions
DECISIONS "Processes page and ace_mem_info (9.4g)" in `.claude/modules/apps/settings.md` (page,
layout, refresh, Kill rules and texts, buttons disabled for a page without keys). What the code
needs beyond it:

```c
// settings_text.h (plain C, host-tested)
// "120 KB free of 320 KB, largest 96 KB" (stx_size for each number).
void stx_heap_text(const ace_heap_info_t *h, char *out, size_t size);
// One list row, fixed-width columns (the font is fixed-width, so columns line up):
// "%4d %-15s %8s %8s %3d %s" -> pid, name, PSRAM (stx_size), fast (stx_size), threads,
// state ("run", "exited", "killed"). Must fit 42 cells (PAGE_W 352 px / 8 px cell = 44,
// minus the list's frame and scrollbar); shorten size texts before names if it doesn't.
void stx_proc_row(const ace_proc_info_t *p, char *out, size_t size);
// Kill is allowed for a running process other than init (pid 1).
bool stx_proc_killable(const ace_proc_info_t *p);
// "End process 12 (term)? Its unsaved work is lost." plus, for name "wm",
// " Every window closes, this one too." and, for pid == self, " This closes Settings."
void stx_kill_question(const ace_proc_info_t *p, int self, char *out, size_t size);
```

A header row above the list: a `ui_label` with the same column format
(`" PID NAME               PSRAM     FAST THR STATE"`, built by the same widths), not a list row.

## Steps
1. `settings_text.[ch]`: the four functions above (include `<ace/mem.h>`, `<ace/proc.h>`).
   Host tests first (below), in `programs/settings/test/test_settings.c` (built by the
   `test_settings` rule in `kernel/Makefile:271`, which already links `settings_text.c`).
2. `settings.c`:
   - `update_buttons` (line 56): `bool keys = pages[app.cur]->model->n > 0;` Apply/Revert
     enabled when `keys && dirty`, Restore defaults enabled when `keys`. Check that
     `sm_load`/`sm_dirty`/`sm_revert`/`may_leave` work with `n == 0` (loops over `n`; read
     `settings_model.c`); add a host test of an empty model (`dirty` false, apply/restore 0).
   - `pages[]` (line 23): append `&page_processes`; `settings.h`: add it to the `extern` line.
3. `page_processes.c` (new; template: `page_system.c`):
   - Model: `static sm_model model = { .ops = &settings_config_ops, .keys = NULL, .n = 0 };`
     (if `sm_*` dereference `keys` with `n == 0`, give it a 1-element dummy array; don't change
     the model's code for this).
   - `build(box, w, h)`: group "Memory" (`ui_group_new`, full width, ~72 px): per heap a
     caption label ("Internal RAM", "PSRAM", 96 px), a `ui_progress` (range 0-1000:
     used * 1000 / total, so sizes over `int` don't overflow; no percent text) and under it the
     `stx_heap_text` label. Below: the header label, a `ui_list` (single selection) filling the
     rest minus 32 px, a "Kill" button (100x24) at the bottom-left.
   - `load()`: `refresh()`. `refresh()`: `ace_mem_info` (on -1 the labels say "Unknown"),
     `ace_proc_list(list, 16)`, sort by pid, remember the selected row's pid (row data =
     pid), `ui_list_clear`, add rows, reselect that pid if still listed (else no selection),
     `update_kill()`. Keep the list's scroll position if the API allows (`ui_list_show` on the
     selected row is enough).
   - `update_kill()`: enabled when a row is selected and `stx_proc_killable` on its entry.
     `UI_CHANGED` on the list calls it.
   - `shown`: `refresh()`, start `ui_timer(2000, true, on_tick, NULL)`; `hidden`:
     `ui_timer_cancel`. `on_tick`: `refresh()`.
   - Kill (`UI_CLICKED`): look up the selected pid in the last list (refresh first if gone:
     then do nothing); `stx_kill_question(p, getpid(), ...)`; `ui_message_box_run(...,
     UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2)`; on Yes `kill(pid, SIGKILL)`; on -1
     `settings_say("Can't end process 12 (term): <strerror>", UI_MB_ERROR)`; then `refresh()`.
     Killing Settings itself just ends; killing `wm` ends Settings with it (it loses the WM).
   - `settings_page page_processes = { .name = "Processes", .model = &model, .build = build,
     .load = load, .shown = shown, .hidden = hidden };` (`check`, `applied` NULL).
4. The ROM build picks up the new `.c` (check `kernel/main/rom.cmake:61`,
   `program_sources_settings`: add `page_processes.c` if the files are listed by name).
5. `make`, `make test`, board: `BOARD_TEST_ARGS="settings"`, then by hand (below).

## Tests
Host (`test_settings.c`):
- `stx_heap_text`: 0 free; free == total; sizes in B, KB, MB (via `stx_size`).
- `stx_proc_row`: a 15-character name, a 1-character name, pid 1 and pid 9999, threads 0,
  sizes 0 and 7.9 MB; every row has the same width (`strlen`) and is <= 42; the state texts
  for RUNNING, EXITED, KILLED and an unknown value ("?").
- `stx_proc_killable`: pid 1 running false; pid 5 running true; pid 5 exited/killed false.
- `stx_kill_question`: plain, `wm`, self, and self named `wm` (both sentences); the output is
  cut cleanly when `size` is small (ends in '\0', no overflow).
- Empty model: `sm_dirty` false, `sm_apply`/`sm_restore` return 0 and write nothing.
Board: `settings.t` stays a smoke test (start, usage). Hand checks for Andre, added to
`.claude/COVERAGE.md` "Checks by hand": open Processes, bars and numbers look right and move;
run `term` from the Start menu, see it appear within 2 s, select it, Kill, Yes: it closes and
its row goes; select `wm`, Kill: the question has the extra sentence (answer No); `init` has
Kill disabled; Apply/Revert/Restore are disabled on this page and come back on another page.

## Docs (in the same commit)
- `doc/user/apps/gui/settings.md`: a "Processes" section (what the bars and columns mean,
  sizes in bytes held by the program, Kill and its warning; the 2 s refresh). Screenshot later
  (docs task, `uidemo`-style: `kernel/tools/screenshot.py`).
- `.claude/modules/apps/settings.md`: Code map gets `page_processes.c`; Behavior gets a
  **Processes** bullet pointing to the doc page; the `settings_text` line mentions the new
  functions.
- `TASKS.md`: mark 9.4g done (both parts), delete this plan file in the same commit.

## Open
Nothing provisional. Out of scope: CPU use per process, sorting by column, a second copy of
Settings refreshing too.
