# Plan: 9.5c Folder mode in the file dialog (`UI_FILE_FOLDER`)

## Goal
A third mode for the library file dialog (9.2.21, `sdk/ui/ui_filedlg.c`, `ui_filedir.c`) to
pick a folder: the IDE's Open Project and New Project (9.5e3). One layer, one tested commit.
Effort S. **Needs 9.2.21 developed** (`plans/ui-file-dialog.md` until then; read the code,
not the plan, once it exists).

## Decisions
See `modules/apps/ui.md`, Decisions, "Tabs, split and folder picker (9.5a-c) planned", and
"File dialog (9.2.21)" for the dialog itself. What the code needs beyond them:
- `ui_file_mode` gains `UI_FILE_FOLDER` (appended: `{ UI_FILE_OPEN, UI_FILE_SAVE,
  UI_FILE_FOLDER }`). Same functions (`ui_file_dialog`, `ui_file_dialog_path`,
  `ui_file_dialog_run`); `filter` must be NULL in this mode (else NULL/-1 EINVAL).
- Default title "Select Folder"; OK button text "Select"; the field's label "Folder:"; no
  "Files of type" drop-down.
- The list shows folders only (`ui__fd_read` with a "folders only" switch).
- Accept (OK or Enter in the field): empty field → the selected folder row if one is selected,
  else the folder shown; typed text → `ui__fd_join(folder, text)`: an existing folder is the
  result, anything else an error box "Folder not found: <path>", stay. Enter or double-click on
  a folder row still enters it (as in the other modes): picking needs the button or Enter in
  the field.
- `/` itself can be the result (the caller decides what's allowed). No read-only check (the
  caller gets the error when it writes).
- The last folder (`static` in `ui_filedlg.c`) becomes the picked folder.

## Steps
1. `ui.h`: the enum value and the comment lines for the mode.
2. `ui_filedir.c`: the folders-only switch in the reader; `ui_filedlg.c`: the mode's labels,
   no drop-down, the accept rules above, the start rule (a path that is a folder → there,
   field empty; a file → its folder).
3. Host tests in `sdk/ui/test/test_ui_filedlg.c`: only folders listed; Select with nothing
   selected returns the folder shown; with a row selected returns that row's folder; typed
   relative and absolute folders; typed missing folder → error box, stays; typed file name →
   error box; a filter in folder mode → EINVAL; `_run` copies the result.
4. Board: `uitest`'s file-dialog mode also opens a folder-mode dialog on `/` and prints the
   rows (`sd/`, `sys/`, no files). `uidemo`: File > Select Folder....
5. Docs (same commit): `doc/developer/gui/ui.md` "### File dialog" gains the mode. Delete
   this plan; mark 9.5c done in `TASKS.md`.

## Open
- No "New Folder" button in the dialog (the IDE's New Project makes the folder itself).
