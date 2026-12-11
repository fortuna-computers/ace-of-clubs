# Widget library (`sdk/ui/`)

Built-in SDK library, tasks 9.2.1-9.2.13 (later tasks add to the map when they land). See [gui.md](gui.md) for the window manager it talks to and [design.md](../../design.md) for the overview. Settled choices: DECISIONS "Widget library (9.2)", "Widget library core (9.2.1)", "Widget clipping (9.2.1)".

- A retained-mode toolkit: the program builds its widgets once, the library keeps the tree, repaints what changed and routes the card's mouse and keyboard events.
- A static library compiled into each program (`ACE_UI` in `sdk/ace.mk`, `sdk/ace-program.cmake`, `kernel/main/rom.cmake`), like `sdk/wm`. Not a shared `.so`, not in the kernel ABI.
- Needs the graphics card in GUI mode and the window manager (`/sys/wm`).
- Keep the Code map below current when a task adds or splits files (DEVELOP adds its files to the map; DOCUMENTATION owns the rest of this file).

## Code map

`sdk/ui/` (`ui_*.c`; the CMake glob is read at configure time, so a new `ui_*.c` needs a reconfigure: touch `kernel/main/rom.cmake`):
- `ui.h`: the public API (the reference): windows, widgets, events, drawing helpers, the widget kinds' functions.
- `ui_internal.h`: shared internals, with one line per file on its job.
- `ui_backend.h`: the library's only contact with the window manager (a narrow interface).
- `ui_backend_wm.c`: the real backend, over `<wm_client.h>` (board only).
- `ui_widget.c`: the widget tree: create, deferred destroy, move, enable, show, flags, user data, callbacks.
- `ui_window.c`: windows (root widgets): created on the WM, the window proc (face, Tab, Enter, Esc), the WM's events.
- `ui_input.c`: the card's mouse and keyboard events routed to widgets, focus, Tab order.
- `ui_paint.c`: dirty areas, the flush (one batch per window), the `ui_draw_*` helpers.
- `ui_loop.c`: `ui_init`/`ui_exit`, `ui_run`, `ui_dispatch`, fd watches and timers; `ui__loop_wait` (the poll `ui_run` and `ui_dialog_run` share).
- `ui_dialog.c`: dialogs (9.2.12a): `ui_dialog_new`/`_end`/`_run`, the dialog state on `ui_win` (dialog, ended, owner), the nested runs' results, aborts (owner destroyed, `ui_exit`, the WM gone). Host test `test/test_ui_dialog.c`.
- `ui_msgbox.c`: message box (9.2.12b) and what both boxes share (wrap helper, buttons that end the dialog, the private tag child that marks a box and holds its field); `ui_inputbox.c`: input box and the `_run` copy into the caller's buffer. `ui_text.c` has `ui__wrap`; `ui_paint.c` has `ui__draw_polygon` and `ui__font_cell`. Host test `test/test_ui_msgbox.c`.
- `ui_theme.c`: colors by role (the WM's `THEME_GET` table, built-in defaults for the rest).
- `ui_text.c`: the generic text of widgets (`ui_widget_set_text`), auto size, multi-line helpers.
- `ui_utf8.c`: strict UTF-8 helpers.
- `ui_label.c`: label (9.2.2).
- `ui_button.c`: push button (9.2.3).
- `ui_toggle.c`: what the check box and radio button share: size, look, press logic.
- `ui_check.c`, `ui_radio.c`: check box and radio button, radio groups, Tab stops (9.2.4).
- `ui_edit.c`: the text field's buffer (UTF-8, cursor, selection, length limit); pure.
- `ui_field.c`: text field (9.2.5): keys, mouse, scrolling, blink, drawing.
- `ui_area.c`: text area (9.2.11): keys, mouse, scrollbars, blink, drawing, append/cap. `ui_rows.c`: its layout into rows (pure; wrap, tabs, row-end affinity); `ui_edit.c` also has `ui__edit_append`.
- `ui_scroll.c`: scrollbar (9.2.6), Win32's model (min, max, page, value).
- `ui_items.c`: a list's rows (text copies, value, selected flag); pure, shared with the drop-down.
- `ui_list.c`: list box (9.2.7), single and extended multi selection.
- `ui_popup.c`: library-private popups: a floating card window owned by a widget (the drop-down's list).
- `ui_dropdown.c`: drop-down (9.2.8), list only.
- `ui_context.c`: context menus (9.2.9): `UI_MSG_CONTEXT` bubbling and `ui_popup_menu`, answered by the WM.
- `ui_clip.c`: the clipboard (9.2.13): `ui_clip_set_text`/`ui_clip_text`, `ui_widget_edit`, and the field's and area's shared helpers (edit keys, paste filter and fit, the built-in Cut/Copy/Paste/Select All menu). Host test `test/test_ui_clip.c`.
- `ui_group.c`: group box (9.2.10): etched frame, caption, a real parent.
- `ui_image.c`: image (9.2.10): a program-owned card slot drawn centered, optional sunken frame.
- `ui_progress.c`: progress bar (9.2.10): range, fill, percent text, busy mode on a 50 ms timer. `ui_draw_clip` (narrows drawing inside PAINT) is in `ui_paint.c`.
- `term/` + `ui_term.h` (9.3a; not in the `ui_*.c` glob: `ACE_UI_TERM` = these + libvterm + `ACE_UI`; a new file needs a reconfigure: touch `kernel/main/rom.cmake`): the terminal widget. `ui_term.h`: `ui_term_new/_write/_size/_pixels/_set_colors/_set_scrollback/_clear_scrollback` and the `UI_TERM_*` events (declared in `ui.h`). `term/ui_term.c`: the proc, libvterm's callbacks (damage invalidates cells; PAINT draws runs of same-pen cells), cursor and text blink, visual bell, title. `term/ui_term_colors.c`: libvterm colors to the card's palette. `term/ui_term_keys.c`: `ui_key` to libvterm keys. `term/ui_term_sb.c` (9.3b): the scrollback ring (compact rows: UTF-8 text plus pen runs; pure). `term/ui_term_sel.c`: the selection model, word bounds and the copied text (pure, rows through a callback). The widget (`ui_term.c`) also has the scrollbar and view offset, selection and drag, clipboard and paste, mouse reports, the right-click menu. `term/ui_term_internal.h`: what they share. Host test `test/test_ui_term.c`. The program is `programs/term/`.
- `test/`: host tests and the fake backend (see "Tests").

Related files outside `sdk/ui/`: `programs/wm/wm_popupmenu.c` (the WM's side of popup menus, see [gui.md](gui.md)), `programs/tests/uitest/`, `programs/tests/uidemo/`, `test/board/ui.t`.

## Adding a widget

What a widget task touches, so plans and developers don't have to search the build files again:
- **Sources**: `sdk/ui/ui_<name>.c`, public functions in `ui.h`, private declarations in a new
  section of `ui_internal.h` (and a line in its file list at the top). The `ui_*.c` glob is read
  at configure time: touch `kernel/main/rom.cmake` after adding a file.
- **A widget that brings its own library** (like the terminal: libvterm): the vendored library
  goes in `sdk/<lib>/` with a `README.ace` (version, URL, files, "upstream unchanged"); the widget
  goes in `sdk/ui/<name>/` with its header `sdk/ui/ui_<name>.h`; programs opt in with
  `ACE_UI_<NAME>` (the widget's sources + the library + `ACE_UI`), defined in `sdk/ace.mk` and
  `sdk/ace-program.cmake` (add `-I` and the headers to the SDK header list there too), used in
  `kernel/main/rom.cmake` as `set(program_sources_<prog> ${ACE_UI_<NAME>})`. Vendored code that
  warns forces `-w` on the whole program (`program_cflags_<prog>`): check first.
- **Widget code pattern**: create with `ui__text_widget_new(fn, parent, proc, ...)` (or
  `ui_widget_new`), state in `ui_widget_data(w)`, flag `UI_FOCUSABLE` for keyboard widgets;
  check the kind at each API call (`w->proc != my_proc` → EINVAL) and report errors with
  `ui__fail(fn, errno, ...)`. A scrollbar is a child `ui_scroll_new(...)` with `ui_on(bar,
  UI_CHANGED, ...)`, hidden when not needed (`ui_area.c` is the model). Events go at the end of
  `ui.h`'s event enum. Font cell: `ui__font_cell`.
- **Host tests**: `sdk/ui/test/test_ui_<name>.c` on the fake backend (`fake_backend.c/h`). Add
  the name to the explicit list in `kernel/Makefile`'s `test` loop (`for t in test_ui ...`); a test
  that links an extra library gets its own lines, like `test_ui_term`.
- **Board and by hand**: a `test_<name>()` in `programs/tests/uitest/uitest.c` (run by
  `test/board/ui.t`, which matches its "N passed, 0 failed" line), and a window in
  `programs/tests/uidemo/uidemo.c` for checks by eye.
- **Docs**: the Code map above (or the widget's own module file, for a series).

## Public API

`sdk/ui/ui.h` is the reference; it is not copied here. Shape: windows are root widgets; typed functions and callbacks outside (`ui_button_new`, `ui_on(w, UI_CLICKED, cb, user)`), a message proc inside each widget kind, so custom widgets are procs too. Errors: NULL or -1 with errno, logged on stderr, never silent. Programs and widgets use built-in fonts 0-4 only.

## Message flow

- Program calls (typed functions) change the widget tree and mark areas dirty (`ui_paint.c` keeps one bounding rectangle per widget).
- The program's loop calls `ui_run` (or `ui_fd` / `ui_dispatch` / `ui_next_timeout`): events from the WM arrive through `ui_backend.h`, `ui_window.c` and `ui_input.c` turn them into widget messages (`UI_MSG_*`: mouse, keys, focus, paint, fit, tab stop, context...). A message not handled bubbles to the parent and then the window (Tab order, Enter/Esc to the default/cancel widget).
- Widgets emit events to program callbacks (`UI_CLICKED`, `UI_CHANGED`, `UI_ACTIVATE`, `UI_MENU`, ...). `UI_CHANGED` is for user actions only; the program's own `*_set` calls are silent.
- Painting: a flush sends one draw batch per window; each widget is clipped by the card's set-clip command (0x9A), cut by its parents' areas.
- The WM side: the backend maps to `wm_client` calls. Theme: `THEME_GET` / `THEME` / `THEME_CHANGED`. Popups: the drop-down's list is a library-private card popup window (`ui_popup.c`); popup menus are drawn and run by the WM (`MENU_POPUP`, answered by `MENU_POPUP_DONE`, protocol 5).

## Tests

- Host (`make test`): `sdk/ui/test/`: `test_ui.c` (core), `test_ui_widgets.c` (text, label, button, check, radio), `test_ui_field.c`, `test_ui_rows.c` (layout and append), `test_ui_area.c`, `test_ui_scroll.c`, `test_ui_list.c`, `test_ui_dropdown.c`, `test_ui_context.c`, over `fake_backend.c/h` (a fake WM that logs calls and lets tests inject events). The Makefile builds the ui tests in a loop over an explicit list of test names, linking the glob of `ui_*.c`.
- Board: `test/board/ui.t` runs `/sys/tests/uitest`, which starts `/sys/wm` itself and checks the library against the real WM and card (what a fake can't). See COVERAGE.md.
- `uidemo` (`programs/tests/uidemo/`, also in the Start menu under Demos): windows for checks by hand: counters and clipping, Buttons, Choices, Fields, Scrollbars, Lists, Drop-downs, Context menus.

## Decisions (from the 9.2.x commit messages)

9.2.1:
- THEME_GET carries a req; the WM answers THEME then a REPLY whose value is the count.
- A paint's clip is the widget's dirty area cut by its parents, plus overlapping areas painted earlier in the same flush, so a parent never covers a child left unpainted.
- Hiding, disabling or destroying the focused widget moves the focus to the next in Tab order; a window with none focused gets its first.
- CHAR is sent only after a KEY_DOWN nobody handled (it bubbles too). `ui_mouse.double_click` added.

9.2.2-9.2.3:
- A first mouse press bubbles up the parents until one handles it; the handler gets the capture; if none, the widget under the pointer keeps it.
- No `strndup` in the SDK (not exported by the kernel): `ui_text.c` copies with malloc/memcpy.
- Multi-line button text: each line centered.

9.2.4-9.2.5:
- A single (or one usable) radio consumes the arrow keys; disabled or hidden radios are skipped by the arrows and the Tab stop; `ui_radio_set` still works on them.
- Shared code of check and radio in `ui_toggle.c`.
- The blink timer is re-armed from PAINT, not from a new core message. Disabled fields draw FACE and no cursor or selection. Ctrl/Alt/Super + character types nothing and bubbles.

9.2.6-9.2.7:
- A held scrollbar arrow pauses while the pointer is off it and resumes; the trough repeat stops when the thumb reaches the pointer. A press on a scrollbar focuses its parent if focusable. The wheel is handled even with nothing to scroll.
- List: the first row of a new list is current; inserting before it keeps the same row current; in single mode arrows select even when the target is the current row; in multi mode Space on a selected current row does nothing; a disabled list draws selected rows inverse; row text is cut at the list's width by whole characters.

9.2.8:
- The popup API stays private (`ui_internal.h`); `UI_MSG_POPUP_CLOSED` is a private number (1000). A pick in the popup is `UI_ACTIVATE` on the private list; the list in popup mode never touches the store's selection.
- The popup is not resized while open if items change. `ui_dropdown_open` with no items returns 0; EINVAL when disabled or hidden. `ui_widget_enable`/`show` call `ui__reap` at the end.

9.2.9:
- The popup menu lives in `wm_popupmenu.c`. "Nothing pickable" = no item that isn't a separator, disabled or a submenu parent. Refusals use the sender's numbering (items from 0, depth max 1).
- The opening release within 4 px picks nothing (fresh until a press or the pointer leaves by more than 4 px). A popup menu opens with nothing highlighted. A release over the menu during the opening grab is also routed to the program. Shift+F10 while open closes it; the Menu key needs no modifiers, Shift+F10 exactly Shift.
- The library keeps at most 8 unanswered popup menus (EBUSY beyond), matched per window oldest-first; entries of gone windows are purged. A DONE for a destroyed widget is logged. A refusal leaves an open popup menu open.

## Open questions

- Default `[ui]` colors, button size (min width 64, padding 24x8, focus inset 3 px), check box size 13 and tick, the text field's look, scrollbar timings (400/50 ms) and 8 px thumb minimum, drop-down feel (press-drag-release across windows, upward placement): Andre checks on the board (`uidemo`).
- Dirty areas are one bounding rectangle per widget: fine until measured.
- Uploaded fonts in widgets (the library can't know their cell size). Scrolling in GUI mode (0x2E is dropped there): scrolled widgets repaint. Leave detection uses the next motion elsewhere.
- The blink period is a library constant, not a `[ui]` key (needs a protocol change).
- Text fields: no read-only mode, input filter or undo; password fields must refuse copy/cut (the clipboard, 9.2.13, exists now: check that the password flag is honored).
- Lists: no horizontal scroll, type-ahead, owner-drawn rows or double-click. `ui_list_*` also takes a drop-down (vs `ui_dropdown_add`...): provisional. The wheel doesn't change a closed drop-down. No mnemonics or button image.
- The popup API (`ui_popup.c`) stays private until a second user (tooltips) needs it.
- Popup menus too tall for the screen are cut, like the bar's. A refused popup menu gives the asking widget no `UI_MENU_CLOSED` (only a log line). Shift+F10 freed from the WM and the 4 px opening-release rule are provisional (OPEN_QUESTIONS "Window manager").
- Bug, task 16.2: a label isn't cleaned when its text changes.
