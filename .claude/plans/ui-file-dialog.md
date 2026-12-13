# Plan: 9.2.21 File dialog (`ui_file_dialog`)

## Goal
A standard modal Open/Save dialog in the widget library (`sdk/ui/`) to pick a
file, browsing `/`, `/sys`, `/sd`... Users later: Notepad (9.4d), the pixel art
editor (9.10), the Markdown viewer (9.11), the IDE (9.5). One layer (the
library), one tested commit. Effort M.

## Decisions
See `modules/apps/ui.md`, Decisions, "File dialog (9.2.21)". What the code
needs beyond it:

```c
// ---- File dialog (task 9.2.21) ---------------------------------------------
typedef enum { UI_FILE_OPEN, UI_FILE_SAVE } ui_file_mode;
// A file dialog (a dialog) over owner (NULL: centered on the screen) to pick a
// file to open or save. title NULL: "Open" / "Save As". path (may be NULL or
// ""): a folder to start in, or a file (its folder, its name in the field).
// filter (may be NULL: all files): "label|pat;pat|label|pat", e.g.
// "Markdown|*.md;*.markdown|All files|*"; the first pair is the initial type.
// cb (may be NULL) is the UI_DIALOG_DONE callback. NULL and errno on failure
// (EINVAL: bad mode, malformed filter).
ui_window *ui_file_dialog(ui_window *owner, ui_file_mode mode, const char *title,
                          const char *path, const char *filter, ui_cb cb, void *user);
// The picked absolute path, valid until its UI_DIALOG_DONE callback returns
// (with UI_ID_OK); NULL and EINVAL for anything but a live file dialog.
const char *ui_file_dialog_path(ui_window *dlg);
// Blocking (ui_dialog_run): path in = the start (as above), out on UI_ID_OK =
// the absolute path picked, untouched otherwise. The result, or -1 and errno
// (EINVAL: path NULL, size 0, bad mode or filter; ENAMETOOLONG: the picked
// path doesn't fit in size - 1, the dialog then returns -1, path untouched).
int ui_file_dialog_run(ui_window *owner, ui_file_mode mode, const char *title,
                       const char *filter, char *path, size_t size);
```

- Filter grammar: pairs separated by `|`, label then patterns, patterns
  separated by `;`, matched on the name only with `fnmatch(pat, name, 0)`
  (`sdk/symbols.txt:293`). Malformed = empty string, odd number of fields, an
  empty label or pattern list. Folders are always listed, whatever the filter.
- Paths: absolute, normalized (no `.`, `..`, `//`, no trailing `/` except `/`
  itself). The longest path handled is 255 bytes (a typed longer one: error
  box).
- Read-only folders for Save: `/` and `/sys` (and below), by prefix only.
- Last folder: a `static char[256]` in `ui_filedlg.c`, set when a dialog ends
  with OK (the picked file's folder) or Cancel (the folder shown).

## What exists (don't rebuild)
- The model: the input box `sdk/ui/ui_inputbox.c` (layout with
  `ui__font_cell(0, ...)`, `ui_dialog_new`, the tag child, `ui__box_button`,
  `ui_window_set_default`/`_set_cancel`, the `_run` form's `UI_DIALOG_DONE`
  hook that copies the result out while the box still exists: `copy_out`).
  Helpers in `sdk/ui/ui_internal.h:405-420` (`UI_BOX_MARGIN`, `UI_BOX_GAP`,
  `ui__box_button_w`, `ui__box_button`). The font dialog (9.2.20,
  `ui_fontdlg.c`, plan `ui-font-dialog.md`) is the closest sibling: if it is
  developed first, copy its shape (own private tag proc, so
  `ui_file_dialog_path` says "not a file dialog" for other boxes).
- Dialogs: `ui_dialog_new`/`ui_dialog_end`/`ui_dialog_run` (`ui.h:131-146`),
  results `UI_ID_*` (`ui.h:122`); a dialog may own a dialog (9.2.12a), so the
  error and "Replace it?" boxes are `ui_message_box_run(dlg, ...)`
  (`ui.h:661`, `UI_MB_YES_NO`, `UI_MB_ERROR`, `UI_MB_QUESTION`...).
- Widgets: list box (`ui.h:547-563`; `ui_list_add(w, text, intptr_t data)`,
  `ui_list_clear`, `ui_list_selected`, `ui_list_select`; Enter emits
  `UI_ACTIVATE`, `UI_CHANGED` on user selection), drop-down (`ui.h:586`), text
  field (`ui.h:464`; Enter emits `UI_ACTIVATE` if set), label, button.
- A double-click on a list row emits `UI_ACTIVATE` only once 9.2.15a
  (`plans/ui-double-click.md`) is developed; until then Enter works and the
  test for double-click is left to that task.
- libc: `opendir`, `readdir`, `stat`, `getcwd`, `qsort`, `strcasecmp`,
  `fnmatch` are all in `sdk/symbols.txt`. `/` is a read-only listing of the
  mount points (`doc/internals/filesystems.md:6`): `sys`, `sd`, `sd2`..., `mq`;
  hide `mq` (only at `/`).
- Source files are globbed (`kernel/Makefile:127` `UI_HOST_SRC`,
  `sdk/ace-program.cmake:64`): new `.c` files need no build edit, only a CMake
  reconfigure (touch `kernel/main/CMakeLists.txt`). Host tests are a list at
  `kernel/Makefile:285`: add `test_ui_filedlg`.

## Steps
1. **`sdk/ui/ui.h`**: the declarations above, after the font dialog section
   (or the input box's if 9.2.20 isn't in yet).
2. **`sdk/ui/ui_filedir.c`** (new, ~200 lines, no widgets, declared in
   `ui_internal.h` as `ui__fd_*`):
   - `ui__fd_filter_parse(const char *filter, ...)`: into a small array of
     {label, patterns}; -1 EINVAL when malformed.
   - `ui__fd_read(const char *dir, patterns, entries*)`: `opendir`/`readdir`,
     skip `.` and `..`, `stat` each for folder or file (ROM entries: `d_type`
     may be unknown, so stat), hide `mq` at `/`, keep folders always and files
     matching any pattern (no filter: all); sort folders first, then files,
     each case-insensitive (`strcasecmp`, tie: `strcmp`). Folders shown as
     `name/`. -1 and errno when the folder can't be opened.
   - `ui__fd_join(const char *dir, const char *typed, char *out, size_t n)`:
     absolute `typed` taken as is, else `dir/typed`; then normalize (`.`, `..`
     above `/` stays `/`, `//`, trailing `/`). ENAMETOOLONG past 255.
   - `ui__fd_parent(path)`, `ui__fd_readonly(path)` (`/`, `/sys`, `/sys/...`).
3. **`sdk/ui/ui_filedlg.c`** (new, ~350 lines):
   - Layout in font 0 cells (`cw`, `ch`), about 400x300, not resizable:
     row 1 a label with the current folder (cut on the left with `...` when
     too long) and an `Up` button at the right; the list (about 12 rows, full
     width); "File name:" label and a field; "Files of type:" label and a
     drop-down (only when a filter is given); OK (text "Open" or "Save",
     default) and Cancel (cancel) bottom-right as in the input box.
   - Tag child first (own proc), holding a private state: mode, current
     folder, parsed filter, the list, field, drop-down, the result path.
   - Navigation (`go(dir)`): read with `ui__fd_read`; on failure an error box
     `"<dir>: <strerror>"` and stay (at start: fall back to the cwd, then `/`);
     on success refill the list (row data: 1 folder, 0 file), set the label,
     keep the field's text.
   - List: `UI_CHANGED` on a file row copies its name to the field (folders
     don't); `UI_ACTIVATE` (Enter, later double-click) on a folder enters it, on
     a file = OK. Backspace in the list (a `UI_MSG_KEY` hook or the list's
     unhandled key reaching the dialog) = Up. `Up` button: `go(parent)`; at `/`
     it does nothing.
   - Field `UI_ACTIVATE` and the OK button share `accept()`: empty field with a
     folder row selected enters it; otherwise `ui__fd_join(folder, text)`; a
     folder → `go` there and clear the field; a pattern (contains `*` or `?`) →
     becomes a one-off filter for the list (Win95 does this; cheap with
     fnmatch); else a file:
     - Open: must exist and not be a folder, else error box "File not found",
       stay.
     - Save: its folder must exist (else error box) and not be read-only
       (`ui__fd_readonly`: error box "<folder> is read-only"); an existing file
       asks `"<name> already exists. Replace it?"` Yes/No (warning icon); No
       stays.
     - Then store the path, update the last folder, `ui_dialog_end(dlg,
       UI_ID_OK)`.
   - Drop-down `UI_CHANGED`: re-read the folder with the chosen pair's patterns.
   - Start (`path`): NULL/"" → last folder, else `getcwd`; a folder → there; a
     non-folder → its folder (if it exists) and its last component in the
     field; a missing folder → cwd, then `/`.
   - `ui_file_dialog_path`: `ui__alive`, tag check, the stored path (NULL
     before OK).
   - `ui_file_dialog_run`: validate, make the dialog with a copy-out hook (on
     `UI_ID_OK`, copy if it fits, else errno ENAMETOOLONG and result -1),
     `ui_dialog_run`.
   - On any failure while building, destroy the dialog, keep errno, return
     NULL (as the input box).
4. **Host tests** `sdk/ui/test/test_ui_filedlg.c` (fake backend, as
   `test_ui_msgbox.c`; a tree made under `mkdtemp`, removed at the end), and
   the list at `kernel/Makefile:285`:
   - `ui__fd_*` directly: sort (folders first, case-insensitive), filter (and
     folders kept), filter parsing (good, malformed → EINVAL), join/normalize
     (`..` at `/`, relative, absolute, trailing `/`, too long), read-only
     prefixes (`/sysx` is not `/sys`), dotfiles listed.
   - The dialog: start on a folder / on a file (name in the field) / NULL
     (last folder after a previous OK) / missing folder (cwd); Enter on a
     folder row enters it; Up; typed relative and absolute folders; Open of a
     missing file stays open (error box shown, answer it); Save of an existing
     file: No stays, Yes ends with OK; Save under `/sys` refused (folder
     doesn't need to exist for the prefix check); drop-down switches the
     filter; `_run` with a small buffer → -1 ENAMETOOLONG; malformed filter →
     NULL EINVAL; `ui_file_dialog_path` on a message box → EINVAL.
5. **Board**: `programs/tests/uitest/uitest.c` + `ui.t`: a mode that opens the
   dialog on `/` and prints the list rows (expects `sd/`, `sys/`, no `mq`),
   then on `/sys`, and cancels (the board can't inject input: read the rows
   through the library, as uitest's other checks do). `uidemo`: File >
   Open... and Save As... entries showing the result in a message box.
6. **Docs, in the same commit**: `doc/developer/gui/ui.md`, "## Dialogs", a
   new "### File dialog" after "### Message and input boxes" (the API, the
   filter grammar, keys, rules, errors); `modules/apps/ui.md` Code map gets
   `ui_filedir.c` and `ui_filedlg.c`; a uidemo screenshot only if cheap.
   Delete this plan file; mark 9.2.21 done in `TASKS.md`.

## Open (record in OPEN_QUESTIONS only if built that way)
- No new folder, rename, delete or refresh (F5) in the dialog.
- No extension added on Save (the app may add one).
- Read-only check by path prefix only (a write-protected SD card isn't seen).
- The Lua binding: `ui.file_dialog{...}` goes into `ui.so` (9.2.14a, see
  `ui-lua.md`).
