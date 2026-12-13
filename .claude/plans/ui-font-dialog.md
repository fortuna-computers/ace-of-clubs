# Plan: 9.2.20 Font dialog (`ui_font_dialog`)

## Goal
A standard modal dialog in the widget library (`sdk/ui/`) to pick one of the
card's built-in fonts (0-4) with a live preview, like Win32's ChooseFont. Users
later: the IDE (9.5), `term` (9.3c), Notepad (9.4d). One layer (the library),
one tested commit. Effort S.

## Decisions
See `modules/apps/ui.md`, Decisions, "Font dialog (9.2.20)". What the code needs
beyond it:

```c
// ---- Font dialog (task 9.2.20) ---------------------------------------------
// A font dialog (a dialog) over owner (NULL: centered on the screen): a list
// of the built-in fonts, a preview of sample text in the selected font, OK
// (default) and Cancel. initial (0-4) is selected first; title NULL: "Font".
// Enter or a double-click on a row: OK; Esc and the close box: Cancel.
// cb (may be NULL) is the UI_DIALOG_DONE callback. NULL and errno on failure
// (EINVAL: initial out of range).
ui_window *ui_font_dialog(ui_window *owner, const char *title, int initial,
                          ui_cb cb, void *user);
// The selected font (0-4), valid until its UI_DIALOG_DONE callback returns;
// -1 and EINVAL for anything but a live font dialog.
int ui_font_dialog_font(ui_window *dlg);
// Blocking (ui_dialog_run): *font is the initial pick; with UI_ID_OK the pick
// is written into it, untouched otherwise. The result, or -1 and errno
// (EINVAL: font NULL or *font out of range).
int ui_font_dialog_run(ui_window *owner, const char *title, int *font);
```

- Names (private table, index = slot): "Fortuna 7x14", "Toshiba 8x15",
  "VGA 8x16", "IBM 8x16", "Tiny5 6x9" (card `doc/protocol.md`, font slots;
  cell sizes already in `sdk/ui/ui_paint.c:400`, `ui__font_cell`).
- Preview text, two lines: `The quick brown fox jumps over the lazy dog` and
  `0123456789 ({[<>]}) !?`.

## What exists (don't rebuild)
- The input box is the model: `sdk/ui/ui_inputbox.c` (layout with
  `ui__font_cell(0, ...)`, `ui_dialog_new`, the tag child, `ui__box_button`,
  `ui_window_set_default`/`_set_cancel`, the `_run` form's `UI_DIALOG_DONE`
  hook that copies the result out while the box still exists: `copy_out`,
  line 114). Helpers in `sdk/ui/ui_internal.h:405-420` (`UI_BOX_MARGIN`,
  `UI_BOX_GAP`, `ui__box_button_w`, `ui__box_button`).
- The box tag (`ui__box_tag_new`, `ui_msgbox.c:82-100`) identifies a box by its
  first child's proc. The font dialog uses **its own** private tag proc in its
  own file (holding the list widget), so `ui_input_box_text` keeps saying "not
  an input box" for it and `ui_font_dialog_font` says "not a font dialog" for
  boxes.
- List box (`ui.h:534-560`): `UI_CHANGED` on each user selection change; Enter
  emits `UI_ACTIVATE`, which with no callback goes to the window's default
  widget (OK). A double-click emitting `UI_ACTIVATE` comes with 9.2.15a
  (`plans/ui-double-click.md`); don't hook `UI_ACTIVATE`, so both reach OK.
- Label (`ui.h:413`): lines split on `\n`, clipped; `ui_widget_set_font`
  (`ui.h:186`) changes its font.
- Source files are globbed (`kernel/Makefile:127` `UI_HOST_SRC`,
  `sdk/ace-program.cmake:64`): a new `sdk/ui/ui_fontdlg.c` needs no build edit.
  Host tests are a list at `kernel/Makefile:285`: add `test_ui_fontdlg`.

## Steps
1. **`sdk/ui/ui.h`**: the declarations above after the input box section.
2. **`sdk/ui/ui_fontdlg.c`** (new, ~150 lines):
   - Validate `initial` (0-4, else `ui__fail(fn, EINVAL, "font %d", initial)`).
   - Layout in font 0 cells (`cw`, `ch`): list at the margin, width 20 cells +
     scrollbar room (or `ui_list_new(..., 0, h)` auto width), height 5 rows;
     to its right, `UI_BOX_GAP` apart, a group box "Preview" holding one label
     with the two preview lines, sized for the largest font: widest line chars
     x 8 px by 2 x 16 px plus padding (compute from `ui__font_cell` over 0-4,
     not hard-coded). Buttons OK/Cancel bottom-right as in the input box.
     Dialog size = content + margins (well under 640 wide).
   - Tag child (own proc, 0x0, never paints) first, holding the list.
   - Fill the list with the 5 names, data = slot; select `initial`; label font
     = `initial`; `ui_on(list, UI_CHANGED, ...)` sets the label's font to the
     selected row's data (and invalidates it).
   - Default OK, cancel Cancel, focus the list; `cb` on `UI_DIALOG_DONE`.
     On any failure destroy the dialog, keep errno, return NULL (as the input box).
   - `ui_font_dialog_font`: `ui__alive`, the tag check, then the list's
     selected row's data.
   - `ui_font_dialog_run`: validate `font`, make the dialog with a copy-out
     hook (on `UI_ID_OK`, `*font = ui_font_dialog_font(dlg)`), `ui_dialog_run`.
3. **Host test `sdk/ui/test/test_ui_fontdlg.c`** over the fake backend (model:
   `test_ui_msgbox.c`, its key presses and `_run` with a timer/fake event),
   and add it to `kernel/Makefile:285`. Cases:
   - Opens with `initial` selected; `ui_font_dialog_font` returns it; the
     dialog is modal with the owner given; NULL title gives "Font".
   - Down/Up change the pick and the preview label's font (`UI_CHANGED`
     path); Home/End reach 0 and 4.
   - Enter ends with `UI_ID_OK` (default button); Esc with `UI_ID_CANCEL`;
     clicking OK / Cancel likewise; the `UI_DIALOG_DONE` callback can read
     `ui_font_dialog_font`.
   - `_run`: OK writes the new pick into `*font`; Cancel leaves it unchanged.
   - Errors: `initial` -1 and 5 → NULL/EINVAL; `_run` with `font` NULL or
     `*font` 7 → -1/EINVAL; `ui_font_dialog_font` on a message box, an input
     box, a plain window, NULL → -1/EINVAL; `ui_input_box_text` on a font
     dialog → NULL/EINVAL.
   - Owner destroyed while it is open → aborted (-1, ECANCELED), as the boxes.
4. **Board check** in `programs/tests/uitest/uitest.c` `test_boxes` (line ~761;
   run by `test/board/ui.t`): open a font dialog over the owner with initial 2,
   check it is modal, owned, focused and centered (same checks as the message
   box), end it with OK by a timer (`end_with_ok`), check the result and that
   `ui_font_dialog_font` in the callback gave 2. Update `ui.t`'s header comment.
5. **Demo** `programs/tests/uidemo/uidemo.c`: a "Font..." button in the
   "Dialogs" window that runs `ui_font_dialog_run` and applies the pick to a
   sample label (update the file's header comment).
6. **Docs**: in `doc/developer/gui/ui.md`, a "### Font dialog" subsection under
   "## Dialogs" (after "Message and input boxes"): the three declarations and
   their behavior. Code map line in `.claude/modules/apps/ui.md`:
   `ui_fontdlg.c`: font dialog (9.2.20). Host test `test/test_ui_fontdlg.c`.
   Optional: a screenshot `doc/developer/gui/img/` via `uidemo` if the docs
   screenshot setup is at hand (`kernel/tools/screenshot.py`).
7. `make test`, build, `make board-test BOARD_TEST_ARGS="ui"`; commit; delete
   this plan file and update the `TASKS.md` row.

## Open
- Nothing open. Lua's `ui.font_dialog` is a line in `plans/ui-lua.md` step 8
  (9.2.14a is not built yet).
