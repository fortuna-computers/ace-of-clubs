# Plan: 9.4d3 Notepad, the core (`programs/notepad/`)

## Goal
`/sys/notepad`: a window with a text area, the File, Edit (without Find,
Replace, Go To), Format > Word Wrap, View > Status Bar and Help menus, open and
save through the file dialog, the unsaved-changes prompt, the status bar.
One layer (the program), one tested commit. Effort M.

Needs 9.4d1 (undo, `ui_area_replace`, `ui_area_set_wrap`, `UI_AREA_CURSOR`,
`ui_widget_can_edit`) and 9.2.21 (`ui_file_dialog_run`). Check both are in
(`grep -n "ui_area_replace\|ui_file_dialog_run" sdk/ui/ui.h`) before starting;
if not, stop and say so.

## Decisions
See `modules/apps/notepad.md`, Decisions, "Notepad (9.4d)". What the code needs
beyond it:

- Constants (`np_text.h`): `NP_MAX 65536` (or 32768 if 9.4d1's measurement
  said so: see OPEN_QUESTIONS "Notepad (9.4d)").
- Window: `ui_window_new(title, 560, 360, UI_RESIZABLE)`; the area fills the
  client part above the status bar (a label one font row high plus 4 px,
  sunken look not needed); `UI_RESIZED` moves both. Status bar hidden: the
  area takes the whole client part.
- Menu ids: an enum in `notepad.c`; Find, Find Next, Find Previous, Replace,
  Go To, Time/Date and Font are in the menu from this task but disabled (9.4d4
  enables them), so the menu's shape is final now.
- Shortcuts: Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S (Save As), Ctrl+Z, Ctrl+Y,
  Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A; later Ctrl+F, F3, Shift+F3, Ctrl+H, Ctrl+G,
  F5. Delete gets no shortcut (a bound Del would be taken by the WM from the
  area's own Delete key). F-keys are `WM_KEY_HID(code)` in `.key`
  (`sdk/wm/wm_proto.h:258`; F3 = 0x3C, F5 = 0x3E); the WM refuses only its own
  keys (`programs/wm/wm_menu.c:40`, F10).
- Untitled: name "Untitled", no path; Save on Untitled = Save As.
- Exit codes: 0; 2 for usage (`usage: notepad [file]`, more than one
  argument); 1 when the WM can't be reached ("notepad: can't reach the window
  manager: ...", as `settings`).

## Pure part: `np_text.[ch]` (host-tested)
- `int np_check(const char *buf, size_t n, size_t *bad)`: 0 if text, else
  -1 with `*bad` = offset of the first NUL or invalid UTF-8 byte.
- `bool np_is_crlf(const char *buf, size_t n)`: the first `\n` is preceded by
  `\r` (no `\n`: false).
- `size_t np_strip_cr(char *buf, size_t n)`: drops each `\r` that comes before a
  `\n` (a lone `\r` stays), returns the new length.
- `char *np_to_crlf(const char *text, size_t *n)`: malloc'd copy with `\n` ->
  `\r\n`.
- `void np_line_col(const char *text, size_t off, unsigned *ln, unsigned *col)`:
  1-based, col in code points.
- `size_t np_line_start(const char *text, unsigned ln)` (9.4d4's Go To; write
  it now with the others, it's 10 lines): `SIZE_MAX` past the last line.
- `void np_title(char *out, size_t size, const char *path, bool modified)`:
  "*name - Notepad" (`name` = basename, or "Untitled").

## I/O part: `np_file.[ch]`
- `int np_load(const char *path, np_doc *d, char *err, size_t errsize)`:
  `stat` (ENOENT is the caller's "new file" case; > `NP_MAX`: the "too big"
  message), read whole, `np_check`, CRLF detect and strip; fills
  `{char *text; bool crlf;}`. Messages as in the Decisions entry.
- `int np_save(const char *path, const char *text, bool crlf, char *err, size_t errsize)`:
  `open(O_WRONLY|O_CREAT|O_TRUNC)`, write all (loop on short writes), close
  (its error counts).

## Steps
1. `programs/notepad/np_text.[ch]`, `np_file.[ch]`, `notepad.c`; in
   `kernel/main/rom.cmake`: `set(program_sources_notepad ${ACE_UI})` (as
   `settings`, `:61`), plus whatever registers a program folder there.
2. `notepad.c`:
   - Arguments, `ui_init`, the window, the area (`ui_area_set_max_length(NP_MAX)`,
     wrap and status bar on), the menu (`ui_window_set_menu`), focus on the area.
   - `notepad file`: `np_load`; ENOENT: empty text, the path kept (a new file);
     other errors: a message box, then an empty Untitled window.
   - Modified: set on the area's `UI_CHANGED`, cleared by a save and a load;
     the title follows (`ui_window_set_title`, check its name in `ui.h`).
   - File: New and Open ask first if modified (`ui_message_box_run(win,
     "Notepad", "Save changes to name?", UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)`;
     Yes saves, and a failed or cancelled save cancels). Open and Save As:
     `ui_file_dialog_run(win, UI_FILE_OPEN/SAVE, NULL, "Text files|*.txt|All files|*", path, size)`,
     starting from the current file's path. Save writes with the file's line
     endings. Exit and the close box (`UI_CLOSE` callback): ask, then `ui_quit`.
   - Edit: Undo, Redo, Cut, Copy, Paste, Select All by `ui_widget_edit(area,
     ...)`; Delete by `ui_area_replace(area, s, e, "")` on the selection.
   - Greying: a `menu_state` of five bools (`ui_widget_can_edit` for UNDO, REDO,
     CUT, COPY; Delete = COPY's), recomputed on `UI_CHANGED` and
     `UI_AREA_CURSOR`; `ui_window_set_menu` again only when it changed.
   - Format > Word Wrap (checked item): `ui_area_set_wrap`. View > Status Bar
     (checked): hide or show the label, resize the area.
   - Status bar text on `UI_AREA_CURSOR` and `UI_CHANGED`: "Ln %u, Col %u | LF|CRLF | UTF-8"
     from `ui_area_selection`'s end and `np_line_col` on `ui_widget_text`.
   - Help > About: a message box "Notepad\nAce of Clubs".
3. `programs/etc/start.menu`: `Notepad = /sys/notepad` after Terminal.
4. Host tests `programs/notepad/test/test_notepad.c` for `np_text.c`, a target
   in `kernel/Makefile` like `test_settings` (`:270-274`), in `make test`.
5. Board test `test/board/notepad.t` (like `settings.t`): usage (exit 2), no
   WM (exit 1), the window in `wm list` with title "Untitled - Notepad",
   `notepad /sd/np.txt` (missing) titled "np.txt - Notepad", gone with the
   program; a 70 KB file opens a box and an "Untitled - Notepad" window (the
   box's text is checked by hand). The menus, editing and saving are by hand (COVERAGE.md "Checks by
   hand": add Notepad's list).
6. Docs: new `doc/user/apps/gui/notepad.md` (what it does, menus and keys,
   limits: 64 KB, UTF-8, line endings; link from `doc/README.md` and
   `doc/user/apps/gui/README.md`), `doc/user/apps/gui/wm.md` if it lists the
   Start menu. `modules/apps/notepad.md` Code map; `design.md` module index
   already has the row.
7. Build, `make test`, `make board-test BOARD_TEST_ARGS="notepad ui"`, a
   screenshot for the doc page (`kernel/tools/screenshot.py -w`), commit,
   delete this plan, update the TASKS.md row.

## Tests (host, `np_text.c`)
- `np_check`: "" ok; ASCII ok; UTF-8 multibyte ok; NUL at 5: -1, bad 5;
  a lone 0xC3 at the end: bad = its offset; overlong 0xC0 0x80: bad.
- `np_is_crlf`: "a\r\nb\n" true; "a\nb\r\n" false; "abc" false; "\r\n" true.
- `np_strip_cr`: "a\r\nb\r\n" -> "a\nb\n"; "a\rb" unchanged; "\r\r\n" -> "\r\n".
- `np_to_crlf`: "a\nb" -> "a\r\nb"; "" -> ""; round trip with strip.
- `np_line_col`: off 0 -> 1,1; after "ab\n" -> 2,1; "é" counts one column;
  off at the end of a text with a final "\n" -> last line + 1, col 1.
- `np_line_start`: line 1 = 0; line past the end = `SIZE_MAX`; line N after a
  final "\n" exists (empty).
- `np_title`: Untitled, a path's basename, the `*`.

## Open
- A file of exactly 64 KB loads; the area's limit is the same, so typing
  then refuses input (the area's normal limit behavior). Fine for now.
- Mixed line endings: the first one decides; a CRLF file's lone `\n` lines
  are saved as CRLF too (silent normalization).
