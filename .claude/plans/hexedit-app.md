# Plan: 9.16b Hex editor, the program (`programs/hexedit/`)

## Goal
`/sys/hexedit`: a window with a `ui_hex` view, the File, Edit, View and Help
menus, open and save through the file dialog, the unsaved-changes prompt,
Find, Go To, the status bar. The file manager's binary files open in it.
One layer (the program), one tested commit. Effort M.

Needs 9.16a2 (`ui_hex_replace`, `ui_hex_set_insert`) and 9.2.21
(`ui_file_dialog_run`). Check: `grep -n "ui_hex_replace\|ui_file_dialog_run"
sdk/ui/ui.h`; if either is missing, stop and say so. Notepad (9.4d3,
`programs/notepad/`, plan `notepad-core.md` until built) is the model for
the window, menus, title, prompt, load and save: if it is built, copy its
patterns (not its code: hexedit has no text checks, CRLF or wrap).

## Decisions
See `modules/apps/hexedit.md`, Decisions, "Hex editor (9.16)". What the code
needs beyond it:

- Constants (`hx_core.h`): `HX_MAX 1048576`.
- Window: `ui_window_new(title, 0-width fit of the view, 360, UI_RESIZABLE)`
  (the view's 0-width fit is 79 cells + scrollbar); the view fills the client
  part above the status bar (a label one font row high plus 4 px);
  `UI_RESIZED` moves both. Status bar hidden: the view takes all of it.
  `ui_hex_set_max_length(view, HX_MAX)`.
- Menu ids: an enum in `hexedit.c`. Shortcuts: Ctrl+N, Ctrl+O, Ctrl+S,
  Ctrl+Shift+S, Ctrl+Z, Ctrl+Y, Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A, Ctrl+F,
  F3 (`WM_KEY_HID(0x3C)`, `sdk/wm/wm_proto.h:258`), Ctrl+G. Delete and
  Insert Mode get no shortcut (the view's own Del and Ins keys; a bound key
  would be taken by the WM).
- Edit commands through `ui_widget_edit(view, ...)`; Delete by
  `ui_hex_replace(view, s, e, NULL, 0)` on the selection (INS only, greyed
  in OVR or without one). Greying: `ui_widget_can_edit` for UNDO, REDO, CUT,
  COPY, recomputed on `UI_CHANGED` and `UI_HEX_CURSOR`; the menu resent only
  when a state (or Insert Mode's check) flips.
- Paste from the Edit menu returning 0 (with a non-empty clipboard): status
  bar text "Clipboard is not hex" until the next cursor move.
- Untitled: name "Untitled", no path; Save on Untitled = Save As. File
  dialog filter `"All files|*"`.
- Exit codes: 0; 2 usage (`usage: hexedit [file]`, more than one argument);
  1 when the WM can't be reached ("hexedit: can't reach the window manager:
  ...", as `settings`).
- Too big: a message box "name is N KB; hexedit opens up to 1 MB" (N rounded
  up), then the Untitled window (as Notepad's too-big case). Other open
  errors: a box naming the path and `strerror`.

## Pure part: `hx_core.[ch]` (host-tested)
- `int hx_parse_find(const char *in, uint8_t *out, size_t size, size_t *n)`:
  `"text"` in double quotes -> its bytes (no escapes; a missing closing quote
  is an error); else hex digit pairs with blanks between bytes allowed
  (`7F454C` and `7F 45 4C` both); 0 or -1 (empty, odd digits, bad char, too
  long: the box says "Enter hex bytes (7F 45 4C) or "text"").
- `int hx_parse_offset(const char *in, size_t *off)`: hex, optional `0x`/`0X`,
  surrounding blanks allowed; -1 on anything else or overflow.
- `long hx_find(const uint8_t *hay, size_t n, const uint8_t *pat, size_t m,
  size_t from)`: first match at >= from, else wraps to [0, from); -1 none.
- `void hx_status(char *out, size_t size, const uint8_t *data, size_t n,
  size_t cursor, size_t sel_len, bool insert)`:
  `Offset 0x1F0 (496) | 0x7F 127 | Sel 12 | OVR | 4096 bytes`; at the end
  (cursor == n) the byte part is omitted; `Sel` only when sel_len > 0.
- `void hx_title(char *out, size_t size, const char *path, bool modified)`:
  `*name - Hex Editor`.

## I/O part: `hx_file.[ch]`
- `int hx_load(const char *path, uint8_t **data, size_t *n, char *err, size_t errsize)`:
  `stat` (ENOENT returned for the caller's new-file case; > `HX_MAX`: the
  too-big message), read whole (loop on short reads).
- `int hx_save(const char *path, const uint8_t *data, size_t n, char *err, size_t errsize)`:
  `open(O_WRONLY|O_CREAT|O_TRUNC)`, write all, close (its error counts).
  If Notepad's `np_file.c` exists and is byte-clean, consider whether one
  shared helper is worth it; don't move Notepad's code in this task.

## Steps
1. `programs/hexedit/hx_core.[ch]`, `hx_file.[ch]`, `hexedit.c`; in
   `kernel/main/rom.cmake`: `set(program_sources_hexedit ${ACE_UI})` (as
   `settings`, `:61`), plus what registers a program folder there.
2. `hexedit.c`: arguments, `ui_init`, window, view, menu, focus on the view;
   load (ENOENT: empty, path kept); modified flag set on `UI_CHANGED`,
   cleared by save and load; title; File New/Open ask first if modified
   (`ui_message_box_run(win, "Hex Editor", "Save changes to name?",
   UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)`; Yes saves, a failed or cancelled
   save cancels); Exit and the close box ask, then `ui_quit`; Edit menu as
   above; Insert Mode (checked) `ui_hex_set_insert`, kept in step with the
   Ins key through `UI_HEX_CURSOR` and `ui_hex_insert`; Find: `ui_input_box_run`
   (prompt "Find (hex bytes or "text"):", the last search as initial text),
   `hx_find` from cursor + 1 (or the selection start + 1), a match selected
   (`ui_hex_select(s, s + m)`), none: a box "Cannot find ..."; F3 repeats
   (no last search: opens Find); Go To: input box "Offset (hex):", >
   length or unparsable: an error box, else `ui_hex_select(off, off)`;
   View > Status Bar; Help > About ("Hex Editor\nAce of Clubs").
3. Host tests `programs/hexedit/test/test_hexedit.c` for `hx_core.c`, a target
   in `kernel/Makefile` like `test_settings` (`:270-274`), in `make test`.
4. Board test `test/board/hexedit.t` (like `settings.t`): usage (exit 2), no
   WM (exit 1), the window in `wm list` titled "Untitled - Hex Editor",
   `hexedit /sd/hx.bin` (missing) titled "hx.bin - Hex Editor", gone with
   the program; a 1.1 MB file (`dd`-like with `head -c` from `/sys/lua`, or
   whatever sbase offers) gives "Untitled - Hex Editor" after the box. The
   menus, editing, Find, Go To and saving by hand: COVERAGE.md "Checks by
   hand" gets a Hex editor list (also: the file manager opens a binary in it).
5. `OPEN_QUESTIONS.md`: remove "Binary files open in `/sys/hexedit`" (File
   manager section); `programs/files/` needs no change (it already spawns
   `/sys/hexedit PATH`; check `files_open.c`). If a files board test expects
   the hexedit spawn to fail, update it.
6. Docs: new `doc/user/apps/gui/hexedit.md` (what it does, the layout, keys,
   OVR/INS, clipboard as hex, Find and Go To syntax, the 1 MB limit; link
   from `doc/README.md` and `doc/user/apps/gui/README.md`); the file
   manager's page where it mentions binary files. `modules/apps/hexedit.md`
   Code map; `design.md` module index already has the row.
7. Build, `make test`, `make board-test BOARD_TEST_ARGS="hexedit ui"`, a
   screenshot for the doc page (`kernel/tools/screenshot.py -w`), commit,
   delete this plan, update the TASKS.md row.

## Tests (host, `hx_core.c`)
- `hx_parse_find`: `7F 45 4C` and `7f454c` -> 3 bytes; `"ELF"` -> 45 4C 46;
  `""` (empty quotes) -1; `"ab` -1; `7F4` -1; `7G` -1;
  "" -1; longer than size -1; `  7F  ` ok.
- `hx_parse_offset`: `1F0`, `0x1f0`, ` 10 `; `-1`, `xyz`, `0x`, "" -> -1;
  `FFFFFFFFFFFFFFFFFF` overflow -1.
- `hx_find`: at 0; from past the only match wraps to it; none -1; pattern
  longer than data -1; match ending at the last byte; from == n.
- `hx_status`: middle of data; cursor == n (no byte part); with a selection;
  INS; 0-byte data.
- `hx_title`: Untitled, basename of a path, the `*`.

## Open
- Find searches forward only (no Find Previous); add Shift+F3 later if
  missed.
- Saving a file the file manager is showing: the pane refreshes on its own
  schedule (as for Notepad).
