# Plan 9.13: the Settings app's Services page

## Goal
A sixth Settings page, **Services**, after Processes: the services init knows, their state,
Start / Stop / Restart, and a "Start at boot" check box saved through Apply. Program layer only
(`programs/settings/`). Needs 3.14 (`sdk/service/`, plans [`service-init.md`](service-init.md), [`service-cmd.md`](service-cmd.md))
and 9.4g2 (the Processes page, which makes key-less pages work and is the template for the
list and the 2 s refresh; `plans/settings-processes.md`).

## Decisions
`modules/apps/services.md`, DECISIONS "Service manager (3.14) and Services page (9.13)" (the
page's last bullet). What the code needs beyond it:

```c
// settings_text.h (plain C, host-tested)
// One list row, fixed-width columns: "%-15s %-8s %5s %s" -> name, state name, pid (blank
// when 0), boot ("yes" or blank). Uses the pending boot flag, not the running one.
// Must fit 42 cells (as stx_proc_row).
void stx_service_row(const service_info *s, bool boot, char *out, size_t size);
// The boot list as edited: is name in the space-separated list; set or clear it.
// The result keeps the other names in order, one space between names, no
// leading/trailing space; empty list -> "" (the page then sets the key to "").
bool stx_word_has(const char *list, const char *name);
void stx_word_set(const char *list, const char *name, bool on, char *out, size_t size);
// Error text for a failed call: "Can't start telnetd: init is not answering." etc.
void stx_service_error(const char *verb, const char *name, int err, char *out, size_t size);
```

## Steps
1. `settings_text.[ch]`: the functions above (include `service.h`), host tests first in
   `programs/settings/test/test_settings.c` (the `test_settings` rule in `kernel/Makefile`
   needs `-I ../sdk/service`; `stx_service_row` only reads the struct, so no library link).
2. `kernel/main/rom.cmake`: `program_sources_settings ${ACE_UI} ${ACE_SERVICE}`.
3. `page_services.c` (new; template: `page_processes.c` from 9.4g2):
   - Model: one key, `init.services`. Restore defaults unsets it (no boot services).
   - `build`: a header label (same column format as the rows), a `ui_list` (single selection)
     filling the page minus ~64 px, then a row of buttons Start / Stop / Restart (80x24), and
     under them the check box "Start at boot" (`ui_check_new`).
   - `refresh()`: `service_list(list, SERVICE_MAX)`; on -1 the list is empty and a label
     under it (or the header) says why (`stx_service_error`-style, e.g. "init is not
     answering"); sort by name; keep the selection by name; rows from `stx_service_row` with
     `stx_word_has(pending init.services, name)`.
   - `update_controls()`: no selection: all disabled. Start enabled unless running; Stop
     enabled when running or waiting; Restart when running; the check box reflects the
     pending list for the selected name.
   - Start / Stop / Restart (`UI_CLICKED`): the call on the selected name, then `refresh()`.
     On -1, `settings_say(stx_service_error(...), UI_MB_ERROR)`. Stop can block up to ~2 s
     (init waits for the process): acceptable, no busy cursor.
   - Check box `UI_CHANGED`: `stx_word_set` on the pending value, `sm_set`, `settings_edited()`,
     redraw the rows (the boot column follows the pending value).
   - `load()`: the check box and rows from the model. `shown`: refresh + 2 s `ui_timer`;
     `hidden`: cancel it (as Processes).
   - `applied`: nothing (init reads `init.services` at boot); the page shows a label "Start at
     boot applies at the next boot; use Start to run it now." under the check box.
4. `settings.c`: append `&page_services` to `pages[]`; `settings.h`: the extern.
5. Code map: `page_services.c` row in `modules/apps/settings.md`; `stx_*` service functions in
   its `settings_text` row. A line in `modules/apps/services.md`'s Code map pointing to the page.
6. Docs (DEVELOP writes): the Settings app's page in `doc/user/apps/gui/` (find it with
   `grep -rl "Processes" doc/user/apps/gui`): a Services section; `doc/user/apps/shell/service.md`
   mentions the page.
7. `test/board/settings.t`: if it opens every page by name, add Services (it must show the
   list without a WM error); otherwise nothing.
8. Run `make test`, `BOARD_TEST_ARGS="settings service"`, then the full battery per `/dev`.
9. TASKS.md: 9.13 done; delete this plan in the same commit.

## Tests
Host: `stx_word_has` (first, middle, last, absent, prefix of another name "tel" vs "telnetd",
empty list, extra spaces in the file value); `stx_word_set` (add to empty, add to a list, add
twice = unchanged, remove first/middle/last, remove absent = unchanged, normalized spacing);
`stx_service_row` (pid blank when 0, 15-char name, fits 42 cells for every state);
`stx_service_error` (ENOENT, ECONNREFUSED, ETIMEDOUT, EALREADY, a spawn errno).
By hand (screenshot for the doc page): start/stop `bt-run` from the page, the boot box then
Apply, reopen Settings and the box is still checked; `config get init.services` shows it.

## Open
- No log viewer; a "Show log" button opening the log in Notepad (9.4d) could come later.
