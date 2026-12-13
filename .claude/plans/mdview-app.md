# Plan: 9.11 Markdown viewer `mdview`

## Goal
`/sys/mdview`: one Markdown file in a window, read-only, on the Markdown view
widget. Opened by the file manager (9.9) for `.md` files or from sh. Edit hands
the file to Notepad.

**Needs** 9.2.18c (`ui_md.h`) and 9.2.21 (`ui_file_dialog_run`). Notepad (9.4d3)
is not needed: until it exists, Edit's spawn fails and an error box says so.

## Decisions
modules/apps/mdview.md, "Markdown viewer (9.11)". What the code needs beyond it:
- Editor: `#define MDV_EDITOR "/sys/notepad"` in `mdview.c` (one place to switch
  to the IDE; 1.7 will move it to `/sys/wm/notepad`).
- Help menu runs `{"/sys/help", "user/apps/gui/mdview.md", NULL}`. Help is 9.12c;
  until then the spawn fails: same error box as Edit.
- Read-only test for Edit: the absolute path starts with `/sys/` (or is `/sys`).
- Max file size: none of our own (the widget has no cap, DECISIONS "Markdown view
  (9.2.18)"); read the whole file with `fstat` + `read` into one buffer; a
  `malloc` failure is an error box like any other ("name: Out of memory").

## Design
- `programs/mdview/mdview.c` only (expected ~350 lines). If link resolution
  grows, split `mdview_link.c` (pure: classify and resolve a link) with host
  tests; Claude's call.
- Build: `kernel/main/rom.cmake`: `set(program_sources_mdview ${ACE_UI_MD})`.
- Start like `programs/settings/settings.c:233` (`ui_init` failure message and
  exit 1). Usage: more than one argument -> `usage: mdview [file]`, exit 2.
- The window: a menu bar (WM menus, shortcuts bound by the WM, as Notepad's
  plan does), the `ui_md` widget filling the client area, resized with the window.
- **Load** (`load(path)`): make the path absolute against the cwd
  (`ace/path.h`), read it, `ui_md_set_text`, set the title `basename - Viewer`,
  remember the path, grey/ungrey Edit. On failure: error box
  `Can't open path: strerror`, keep the old page if any; at startup (no page
  yet) go to the Open dialog, and Cancel there exits 1.
- **Open** (Ctrl+O): `ui_file_dialog_run(win, UI_FILE_OPEN, "Open",
  "Markdown|*.md|All files|*", path, size)`, starting at the current file.
- **Reload** (F5): `load(current)` and then `ui_md_set_scroll` back to the old
  scroll position (clamped by the widget).
- **Links** (`UI_LINK`, arg the target as written):
  1. starts with `#`: `ui_md_scroll_to_anchor(target + 1)`; ENOENT: ignore.
  2. has a scheme (`[a-z]+:`) or is not a `.md` path (before any `#`): message
     box `Can't open link: target`.
  3. else resolve the path part against the current file's folder (`ace/path.h`
     normalize `..`), `posix_spawn` `{"/sys/mdview", resolved, NULL}`; the `#`
     part is dropped (mdview has no anchor argument; keep it simple).
  Spawned children are not waited for: do what `programs/wm/wm_start.c:119`
  does for reaping (the same choice as files-app.md's Open).
- **Edit** (Ctrl+E): `posix_spawn` `{MDV_EDITOR, path, NULL}`; failure: error box
  `Can't start /sys/notepad: strerror`.

## Steps
1. `programs/mdview/mdview.c` and the `rom.cmake` line.
2. If written, `mdview_link.c` with `programs/mdview/test/test_mdview.c` and a
   `test_mdview` rule in `kernel/Makefile`'s host test list (like `test_ping`).
3. Board test `test/board/mdview.t`, like `test/board/settings.t`: usage
   (`mdview a b` -> exit 2), no WM (exit 1 with the message), then with the WM
   running: `mdview /sys/doc/README.md` (or a test file written to `/sd` if
   9.12a is not in yet) and `wm list` shows `"README.md - Viewer"`; killed with
   the program; nothing refused in `wm.log`.
4. File manager: if 9.9c is already in, change `.md` in its open table
   (`fo_open_with`, `programs/files/`) from Notepad to `/sys/mdview`, and its
   host test. If not, leave it: 9.9c's plan says so.
5. Docs: new `doc/user/apps/gui/mdview.md` (usage, menus and keys, links, Edit),
   linked from `doc/user/apps/gui/README.md`, `doc/user/apps/README.md` if it
   lists the GUI apps, and `doc/README.md`'s tree; a screenshot if the board is
   free (`kernel/tools/screenshot.py -w`). If 9.9c is in, update its page's open
   table too.
6. `.claude/modules/apps/mdview.md` Code map; `.claude/COVERAGE.md`: `mdview.t`
   and the by-hand checks (open, links of each kind, Edit greyed on `/sys`,
   Reload keeps the scroll).
7. `make`, `make test`, `make board-test BOARD_TEST_ARGS="mdview"`; delete this
   plan; update the `TASKS.md` row.

## Tests (by hand, listed in COVERAGE)
- A page with `#anchor` links, a relative `../x.md#sec` link, an `https://` link
  and a `.png` link: scroll, new window, box, box.
- `mdview /sys/doc/README.md`: Edit greyed. A file on `/sd`: Edit starts Notepad.
- `mdview /sd/missing.md`: error box, then the Open dialog; Cancel exits 1.

## Open
- None.
