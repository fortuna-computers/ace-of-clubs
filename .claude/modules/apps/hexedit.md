# Hex editor (`/sys/wm/hexedit`, task 9.16)

A GUI hex editor: one hex view (offset | 16 bytes | ASCII), File / Edit / View / Help menus, a status bar. C on `sdk/ui`. The file manager (9.9) opens binary files with it (`/sys/wm/hexedit PATH`, `modules/apps/files.md`); no Start menu entry. Built in three tasks: 9.16a1 the library widget `ui_hex`, view part (`plans/hex-view.md`), 9.16a2 its editing (`plans/hex-edit.md`), 9.16b the program (`plans/hexedit-app.md`). What it does for users: `doc/user/apps/gui/hexedit.md` (written by 9.16b); the widget's API: `doc/` page of `ui.h` (written by 9.16a1/a2).

## Code map

The widget's files go in [ui.md](ui.md)'s Code map (9.16a1, a2). The program (`programs/wm/hexedit/`):
- `hexedit.c`: window, menus, view, the file document (a `ui_doc`: `doc_load`/`doc_save`), Find and Go To wiring.
- `hx_core.[ch]`: pure parts: find/offset parsing, search, status text (host-tested).
- `hx_file.[ch]`: load and save a whole file.
- `test/test_hexedit.c`: host test.

## Decisions

- **2026-12-13, Hex editor (9.16).** (Andre.)
  - **GUI program** on `sdk/ui`, not a terminal one: the file manager opens it directly and it fits the desktop. Not usable from sh over the UART (vi or `od` there).
  - **The hex view is a library widget `ui_hex`** (`sdk/ui/ui_hex.c`, API in `ui.h`), not private to the program: host-tested like the other widgets, reusable (a memory viewer, a debugger, the Lua binding later).
  - **The widget owns a copy of the whole file** (`ui_hex_set_data`), not a read callback with an edit overlay: simplest API, edits and undo inside the widget. The program refuses files over 1 MB (`HX_MAX`): "name is N KB; hexedit opens up to 1 MB".
  - **Overwrite by default, Insert toggles insert mode** (Ins key or Edit > Insert Mode; status bar OVR/INS). INS: Del/Backspace delete bytes, Cut works, paste inserts. OVR: Cut and Delete greyed, Backspace moves left, paste overwrites and is cut at the end of the data; typing at the end (the position past the last byte) appends a byte in both modes, so a new file can be filled.
  - **Look**: 16 bytes a row whatever the width; `0001F0:  7F 45 4C 46 01 01 01 00  00 00 ... |.ELF....|` (8 hex digits of offset, two groups of 8, ASCII column 0x20-0x7E, others `.`). Changed bytes not colored.
  - **Two panes, one cursor**: Tab switches the hex and ASCII panes (the active pane draws the cursor, the other an outline). Hex pane: two hex digits per byte (high nibble, then low; the cursor moves on after the low one). ASCII pane: a printable character writes its byte. Keys: arrows, PgUp/PgDn, Home/End (row), Ctrl+Home/End (data); Shift extends the selection; click sets the cursor in the clicked pane, drag selects, wheel scrolls. The selection shows in both panes.
  - **Clipboard (text only, `ui_clip_*`)**: Copy from the hex pane gives `7F 45 4C 46` (upper case, one space between bytes); from the ASCII pane the ASCII column's characters (non-printables as `.`). Paste in the hex pane parses hex digit pairs (blanks and line breaks skipped); anything else, or an odd number of digits, is refused (nothing changes; the library has no beep; `ui_widget_edit` returns 0 and the program shows "Clipboard is not hex" in the status bar). Paste in the ASCII pane takes the text's bytes as they are.
  - **Undo in the widget**, with 9.4d1's `UI_EDIT_UNDO`/`UI_EDIT_REDO`, `UI_MSG_CAN_EDIT` and `ui_widget_can_edit` (so 9.16a2 comes after 9.4d1). Typed bytes group into one step until a cursor jump or a switch between typing and deleting; paste, cut, delete, `ui_hex_replace`: one step each; capped at 32 KB of saved bytes per widget (oldest go; the newest is always kept); redo dropped by a new edit; `ui_hex_set_data` clears the history.
  - **The program**: `hexedit [file]` (missing file = a new one with that name; none = "Untitled"). Menus File (New, Open, Save, Save As, Exit), Edit (Undo, Redo, Cut, Copy, Paste, Delete, Select All, Find Ctrl+F, Find Next F3, Go To Ctrl+G, Insert Mode checked), View (Status Bar), Help (About). Title `*name - Hex Editor`; saved in place (truncate and write, as Notepad); the unsaved-changes prompt as Notepad.
  - **Find**: an input box taking hex bytes (`7F 45 4C`) or text in double quotes (`"ELF"`); searches forward from after the cursor, wraps to the start; F3 repeats. Not Notepad's find dialog (its case/whole-word options are about text). No replace.
  - **Go To**: an input box, a hex offset (`1F0`, `0x` optional); past the end (> length): an error box.
  - **Status bar**: `Offset 0x1F0 (496) | 0x7F 127 | Sel 12 | OVR | 4096 bytes` (the byte part blank at the end of the data, `Sel` only with a selection).
  - **Left out**: Lua binding (a later task if wanted), data inspector, bytes-per-row option, change coloring, replace, several windows, remembered settings, Start menu entry.
  - Why: Andre's picks (2026-12-13), on the model of Notepad for the program shell.
- **2026-12-18, Window width (16.48).** (Andre.) The window opens as wide as the hex view's natural width (one full row plus the scrollbar: 574 px at font 0), measured from the widget at startup and set with `ui_window_resize`, not hard-coded. Height stays 360. No clamp to the screen (574 fits 640 and 848). Why: a fixed 520 cut every row; measuring follows the font.

## Open questions

None yet.

- **Width (16.48):** the window is resized from a 50 ms timer once the WM has placed it, because a resize asked before the WM's first GEOMETRY is overwritten by the placement; the width is measured from the view (`w = 0`), not hard-coded. It may show at 520 px for a moment before it grows.
