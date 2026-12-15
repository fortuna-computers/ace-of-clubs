# 16.26c `ui_doc.h`: the file document of notepad, hexedit and pixed

Decision: DECISIONS "Shared helpers (16.26)". Review §10.9 (notepad/hexedit share doc_name,
say, save/save_as/confirm_discard/open/quit, title, load/save loops); pixed has the same
(`pixed.c:316-430`). Independent of 16.26a/b (lives in `sdk/ui`, not `sdk/util`).

## Today (checked)
- notepad (`programs/wm/notepad/notepad.c`): `say` :48, `doc_name` :53, `update_title` :61
  (`np_title`, `np_text.c:105`: `"*name - Notepad"`, `*` when modified, "Untitled" when no
  path), `save_to` :~170, `save_as` :181 (file dialog seeded with the path or `/sd/`; restores
  the old path on failure), `save` :198, `confirm_discard` :204 ("Save changes to NAME?",
  Yes/No/Cancel), `do_open` :~240 (missing file = new document under that name; other errors:
  "Can't open PATH: ERR" then an empty Untitled), `cmd_open`, `quit` :267.
- hexedit (`programs/wm/hexedit/hexedit.c`): the same functions at :42-280, `hx_title`
  (`hx_core.h:28`).
- pixed (`programs/wm/pixed/pixed.c`): `save_as`/`save`/`confirm_discard`/`do_open`/`cmd_open`
  at :316-430, `px_title`; New asks for a size first (`cmd_new` :424), so "new" content stays
  the app's.
- Adding a file to the library: `.claude/modules/apps/ui.md` "Adding a widget" (`ui_*.c` is a
  glob in `sdk/ace-program.cmake:68`; the host-test ui library in `test/host.mk`).

## Interface (`sdk/ui/ui_doc.h`, `sdk/ui/ui_doc.c`)
The doc owns the path, the modified flag and the dialogs; the app owns the content.
```c
typedef int (*ui_doc_io)(void *user, const char *path, char *err, size_t errlen); // 0 or -1, errno set

typedef struct {
    ui_widget *win;            // dialogs' parent; its title is kept as "[*]NAME - APP"
    const char *app;           // "Notepad": title suffix and message-box caption
    const char *filter;        // file dialog filter, as ui_file_dialog_run takes it
    ui_doc_io load, save;
    void *user;
    char path[256];            // "" = Untitled
    bool modified;
} ui_doc;

void ui_doc_init(ui_doc *d, ui_widget *win, const char *app, const char *filter,
                 ui_doc_io load, ui_doc_io save, void *user);
const char *ui_doc_name(const ui_doc *d);        // the base name, or "Untitled"
void ui_doc_set_path(ui_doc *d, const char *path); // after the app installed new content ("" = Untitled); clears modified
void ui_doc_set_modified(ui_doc *d, bool modified); // updates the title when it changes
bool ui_doc_confirm_discard(ui_doc *d);           // true: unmodified, saved, or the user said No
bool ui_doc_save(ui_doc *d);                      // Save As when Untitled
bool ui_doc_save_as(ui_doc *d);
// Load path (NULL: ask with the Open dialog, seeded with the path or "/sd/"). Does not ask to
// discard (the caller does, so New/Open/Quit read the same). A missing file (ENOENT from
// load): true, path set, the app's content left as load made it (empty). Other errors: an
// error box "Can't open PATH: ERR", path set to "", false. Cancelled dialog: false, nothing
// changes.
bool ui_doc_open(ui_doc *d, const char *path);
void ui_doc_error(ui_doc *d, const char *text);  // a message box with the app's caption
```
Save errors show "Can't save PATH: ERR" and leave path/modified as they were (Save As restores
the old path). The title format is notepad's today (`*` prefix, "Untitled", " - APP").

## Steps
1. `ui_doc.[ch]` + host test `sdk/ui/test/test_ui_doc.c` (the ui tests' fake backend; message
   boxes and the file dialog have test hooks: see `test_ui_msgbox.c`, `test_ui_filedlg.c`).
2. notepad: `ui_doc` in `app`; its load/save callbacks wrap `np_load`/`np_save` (load installs
   the text, keeps `crlf`); `np_title` and the local functions go; the area's `UI_CHANGED`
   calls `ui_doc_set_modified(true)`. Host tests in `programs/wm/notepad/test/` that cover
   `np_title` move to `test_ui_doc.c` or go.
3. hexedit: the same with `hx_load`/`hx_save`, `hx_title` goes.
4. pixed: the same; New stays `ask_size` + install + `ui_doc_set_path(d, "")`.
5. `.claude/modules/apps/ui.md` Code map: `ui_doc.[ch]`; `notepad.md`, `hexedit.md`, `pixed.md`
   Code maps where they list the removed functions.
6. `make test`, `make board-test BOARD_TEST_ARGS="notepad hexedit pixed"`, then the full battery.

## Tests
- Host `test_ui_doc.c`: name/title for "" and a path, `*` after set_modified, title updates
  only on a change; confirm_discard unmodified -> true with no box; modified + Yes -> save
  called, true; + No -> true, no save; + Cancel -> false; save when Untitled -> Save As dialog;
  Save As cancelled -> false, path unchanged; save error -> box, path restored, still
  modified; open missing -> true, path set, unmodified; open error (EACCES) -> box, path "",
  false; open dialog cancelled -> false, nothing changed.
- Board: `notepad.t`, `hexedit.t`, `pixed.t` unchanged (they drive the same behavior).

## Docs (DEVELOP updates them in the same commit)
- `doc/developer/gui/ui-widgets.md` or `ui.md` (whichever lists the dialogs; check): a
  "File documents (`ui_doc.h`)" section with the calls above (behavior and errors).

## Open
- None.
