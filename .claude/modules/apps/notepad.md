# Notepad (`/sys/wm/notepad`, task 9.4d)

A plain-text editor after Windows' `notepad.exe`: one text area, File / Edit / Format / View / Help menus, a status bar. C on `sdk/ui`. In the Start menu (`Notepad = /sys/wm/notepad`). Built in four tasks: 9.4d1 undo and text area additions (library), 9.4d2 find dialog (library), 9.4d3 program core, 9.4d4 find, replace, go to, font and remembered settings. What it does for users: `doc/user/apps/gui/notepad.md` (written by 9.4d3).

## Code map

Filled by 9.4d3 and 9.4d4 (file -> one-line purpose). Sources in `programs/wm/notepad/`:

- `notepad.c`: the window, menus (Find, Replace, Go To, Time/Date and Font greyed until 9.4d4), status bar, the file document is a `ui_doc` (`ui_doc.h`; callbacks `doc_load`/`doc_save`).
- `np_text.[ch]`: pure helpers (UTF-8 check, CRLF detect/strip/add, line and column, line start, find, replace all, time/date); `NP_MAX`.
- `np_file.[ch]`: `np_load`, `np_save`.
- `test/test_notepad.c`: host tests of the three above; board test `test/board/notepad.t`.

(file -> one-line purpose) The library parts (9.4d1, 9.4d2) go in [ui.md](ui.md)'s Code map.

## Decisions

- **2026-12-13, Notepad (9.4d).** (Andre.)
  - **Base widget: the text area** (`ui_area`, 9.2.11), not the code editor (9.2.19): it exists and has word wrap, Notepad's signature; the code editor has no wrap, shows a gutter and isn't built yet.
  - **Undo in the library** (9.4d1), for the text area and the text field: `UI_EDIT_UNDO`/`UI_EDIT_REDO` appended to `ui_edit_cmd`, keys Ctrl+Z / Alt+Backspace and Ctrl+Y, `ui_widget_can_edit` to grey menu items, Undo first in the built-in right-click menu. Multi-level, word-sized runs (typing groups until a blank after a word, a cursor jump or a switch between typing and deleting; paste, cut, replace: one step each), capped at 32 KB of text per widget (oldest go; the newest step is always kept); a redo history dropped by any new edit; `ui_widget_set_text` clears the history. Not single-level (classic Notepad): too little use for the ~80 lines saved.
  - **Text area additions** (9.4d1): `ui_area_replace` (one undoable step, silent like the other program calls: how the app does Replace, Delete, Time/Date), `ui_area_set_wrap` (wrap on and off at run time), event `UI_AREA_CURSOR` (the user moved the cursor or selection: the status bar's Ln/Col).
  - **Find dialog: a library standard dialog** (9.4d2, `ui_find_dialog`, like Win32's FindText/ReplaceText), for Notepad, the IDE and the Markdown viewer; not Notepad's own. It doesn't search: its buttons emit `UI_FIND` with a request (action, what, with, flags) and the app searches its own text and shows "Cannot find" itself, so it serves any widget. Options: Match case, Whole word, Wrap around, Up/Down; case folding ASCII only.
  - **Modal, with F3** (no WM change): Find's "Find Next" emits and closes the dialog (the match selected); F3 / Shift+F3 repeat forward / backward with the last request. Replace stays open (Find Next, Replace, Replace All act on the owner's text through the events, the owner repaints while the dialog's nested loop runs) until Cancel. Not truly modeless: that needs WM "owned windows" (a protocol change), not worth it now.
  - **The program**: `notepad [file]` (a missing file = a new one with that name). Menus File (New, Open, Save, Save As, Exit), Edit (Undo, Redo, Cut, Copy, Paste, Delete, Find, Find Next F3, Find Previous Shift+F3, Replace, Go To, Select All, Time/Date F5), Format (Word Wrap, Font), View (Status Bar), Help (About); shortcuts bound by the WM menu, Edit commands through `ui_widget_edit(ui_window_focused(...))`. Undo/Redo/Cut/Copy/Delete greyed, the menu set resent only when one of those states flips. Title "name - Notepad", `*` first when modified (cleared by Save, not by undoing back). Close, New and Open with changes ask "Save changes to name?" (Yes/No/Cancel). Open and Save As through the file dialog (9.2.21), Font through the font dialog (9.2.20).
  - **Files**: up to 64 KB (the area's cap raised to it; 9.4d1 measures typing at 64 KB on the board, above ~50 ms per key the cap drops to 32 KB); bigger: refused ("name is N KB; Notepad opens up to 64 KB (try vi)"). UTF-8 only: invalid UTF-8 or a NUL byte refuses the file ("not a text file (byte N)"), no lossy load. Line endings from the first one: CRLF files are loaded without the `\r`s and saved back with CRLF; the status bar shows LF or CRLF; the final newline kept as found. Saved in place (truncate and write), not temp + rename (FatFs can't rename over a file); errors in a box naming the file.
  - **Status bar** (on by default): "Ln 12, Col 5 | LF | UTF-8", Col in code points from 1. **Go To** is an input box for a line number, greyed with word wrap on (as in Windows); out of range: error box. **Time/Date** inserts `HH:MM YYYY-MM-DD`.
  - **Remembered**: `[notepad]` keys `wrap` (1), `statusbar` (1), `font` (0), written when changed; defaults in `system.conf`.
  - **Left out**: printing, zoom, several windows, autosave, a Lua binding of the find dialog.
  - Why: Andre wanted Windows Notepad as the model; library pieces (undo, find dialog) are shared with the IDE and the Markdown viewer.

## Open questions

See OPEN_QUESTIONS "Notepad (9.4d)".
