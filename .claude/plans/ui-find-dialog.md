# Plan: 9.4d2 Find and Replace dialog (`ui_find_dialog`)

## Goal
A standard modal Find / Replace dialog in the widget library, like Win32's
FindText/ReplaceText. It doesn't search: it hands the app requests. Users:
Notepad (9.4d4), later the IDE (9.5) and the Markdown viewer (9.11). One layer
(the library), one tested commit. Effort S.

## Decisions
See `modules/apps/notepad.md`, Decisions, "Notepad (9.4d)" (library dialog,
modal, events, options). What the code needs beyond it:

```c
// ---- Find dialog (task 9.4d2) ----------------------------------------------
#define UI_FIND_CASE 0x01   // match case (else ASCII letters fold)
#define UI_FIND_WORD 0x02   // whole words only
#define UI_FIND_UP   0x04   // search backward
#define UI_FIND_WRAP 0x08   // go on from the other end
#define UI_FIND_TEXT_MAX 128   // bytes, NUL included, of what and with
typedef enum { UI_FIND_NEXT, UI_FIND_REPLACE_ONE, UI_FIND_REPLACE_ALL } ui_find_action;
typedef struct {
    ui_find_action action;
    unsigned flags;
    char what[UI_FIND_TEXT_MAX];   // never "" in a UI_FIND event
    char with[UI_FIND_TEXT_MAX];   // "" in find mode
} ui_find_req;
// A Find (replace false) or Replace dialog over owner (a window; NULL:
// centered, owns nothing). init (may be NULL) fills the fields and options.
// cb gets UI_FIND (arg ui_find_req *, valid during the call) for each button
// press, and UI_DIALOG_DONE. Find: "Find Next" emits UI_FIND, then the dialog
// ends with UI_ID_OK. Replace: "Find Next", "Replace", "Replace All" emit and
// the dialog stays; Cancel / Esc / the close box end it (UI_ID_CANCEL).
// NULL and errno (EINVAL: owner not a window).
ui_window *ui_find_dialog(ui_window *owner, bool replace, const ui_find_req *init,
                          ui_cb cb, void *user);
// Blocking form (ui_dialog_run): req in = the initial state (as init), out =
// the last request sent (action, flags, texts), so F3 can repeat it. The
// result, or -1 and errno (EINVAL: req NULL).
int ui_find_dialog_run(ui_window *owner, bool replace, ui_find_req *req,
                       ui_cb cb, void *user);
// Window events: new, after UI_DIALOG_DONE
UI_FIND,   // find dialog: a button asked for a search (arg ui_find_req *)
```

- Look (Win95 Find): "Find what:" field (and "Replace with:" in replace
  mode), check boxes Match case, Whole word, Wrap around; a group
  "Direction" with Up/Down radios in find mode only (replace searches down);
  buttons on the right: Find Next (default), [Replace, Replace All,] Cancel.
  Fixed size, laid out with `ui__font_cell(0, ...)` like the input box; the
  title "Find" / "Replace".
- Find Next, Replace and Replace All are disabled while "Find what" is
  empty. Fields limited to `UI_FIND_TEXT_MAX - 1` bytes.
- The app may open a message box over the dialog from its callback
  (`ui_message_box_run(dlg, ...)`, a dialog may own a dialog, 9.2.12a), and
  may change the owner's text: the owner repaints while the dialog's nested
  loop runs.

## What exists (don't rebuild)
- The input box `sdk/ui/ui_inputbox.c`: layout, `ui_dialog_new`, the private
  tag child, `ui__box_button`, `ui_window_set_default`/`_set_cancel`, the
  `_run` form's copy-out in its `UI_DIALOG_DONE` hook. Helpers
  `UI_BOX_MARGIN`, `UI_BOX_GAP`, `ui__box_button_w`, `ui__box_button`
  (`sdk/ui/ui_internal.h`, "box" section). If the font dialog
  (9.2.20, `ui_fontdlg.c`) or the file dialog (9.2.21, `ui_filedlg.c`) is in,
  copy its shape (its own tag proc).
- Widgets: text field (`ui_field_new`, `ui_field_set_max_length`,
  `UI_CHANGED`), check box, radio buttons and group box, button
  (`ui_widget_enable`).
- `ui_dialog_new`/`_end`/`_run` and their abort rules (`ui.h:114-146`).

## Steps
1. **`ui.h`**: the declarations above, after the file dialog's section (or the
   input box's).
2. **`sdk/ui/ui_finddlg.c`** (new, ~250 lines): build, the enable rule on
   "Find what" changes, the buttons filling a `ui_find_req` and calling
   `ui_emit(dlg, UI_FIND, &req)`, Find Next ending the find-mode dialog
   after the emit, the `_run` form (keeps the last request in the dialog's
   state, copied out in `UI_DIALOG_DONE`). Reconfigure: touch
   `kernel/main/rom.cmake`.
3. **Host test** `sdk/ui/test/test_ui_finddlg.c` (in the `kernel/Makefile:285`
   list): see Tests.
4. **uidemo**: a "Find..." button in its Dialogs window that runs the dialog
   over a text area and does a plain search there (shows the use; no
   board check beyond `ui.t` still passing).
5. **Docs**: `doc/developer/gui/ui.md` (Dialogs: the find dialog, `UI_FIND`
   in the events table); `modules/apps/ui.md` Code map: `ui_finddlg.c`.
6. Build, `make test`, `make board-test BOARD_TEST_ARGS="ui"`, commit, delete
   this plan, update the TASKS.md row.

## Tests (host, fake backend)
- Find mode: init "abc" + CASE; Find Next emits one `UI_FIND` (NEXT, "abc",
  CASE) and then `UI_DIALOG_DONE` with OK; `_run` returns OK with req holding it.
- Up radio sets `UI_FIND_UP`; Wrap and Whole word set theirs.
- Empty "Find what": the three buttons disabled; Enter does nothing.
- Replace mode: Find Next, Replace, Replace All each emit with their action
  and `with`; the dialog stays; Cancel ends with CANCEL and `_run`'s req holds
  the last request sent (the texts typed after it are not kept).
- Replace mode has no Direction group (flags never have UP).
- A message box opened from the callback over the dialog works and returns.
- Owner destroyed while open: ends with -1 ECANCELED (the dialog rules).
- 127-byte limit on both fields; `_run` with req NULL: EINVAL.

## Open
- Lua binding (`ui.find_dialog{...}`): later, with a Lua user.
- No "Find" history drop-down (Win32 has none either).
