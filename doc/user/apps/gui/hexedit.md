# Hex Editor

## What it does

Shows and edits the bytes of a file: a hex view with the offset on the left and
the ASCII text on the right. Open it from the Start menu (**Programming**, **Hex Editor**); the File Manager opens binary files in it. From a
terminal:

```
hexedit [file]
```

A `file` that doesn't exist opens an empty window that will create it when you
save. With no argument the window is titled "Untitled". Files over 1 MB are
refused (a box says so and an empty window opens).

The title is "name - Hex Editor", with a `*` in front while there are unsaved
changes.

## How to use it

### The view

The window opens wide enough to show a full row (offset, 16 bytes, ASCII
column) and the scrollbar.

Each row is 16 bytes: an 8-digit hex offset, the bytes in two groups of eight,
and the ASCII column (printable characters, `.` for the others). The cursor is
in the hex pane or the ASCII pane; **Tab** switches. The hex pane takes two hex
digits per byte; the ASCII pane writes the character typed. Arrows, PgUp/PgDn,
Home/End (row) and Ctrl+Home/End (data) move; Shift extends the selection; the
mouse clicks, drags and scrolls.

### Overwrite and insert

The editor starts in **overwrite** mode: typing replaces bytes, Backspace moves
left, and Cut and Delete are greyed. **Insert** mode (the Ins key, or Edit >
Insert Mode) makes typing insert, and Backspace, Delete, Cut and Delete remove
bytes. Typing past the last byte appends in both modes. The status bar shows
OVR or INS.

## Keys

| Menu | Items |
|---|---|
| File | New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As (Ctrl+Shift+S), Exit |
| Edit | Undo (Ctrl+Z), Redo (Ctrl+Y), Cut (Ctrl+X), Copy (Ctrl+C), Paste (Ctrl+V), Delete, Find (Ctrl+F), Find Next (F3), Go To (Ctrl+G), Select All (Ctrl+A), Insert Mode |
| View | Status Bar |
| Help | About |

- **Copy** from the hex pane puts `7F 45 4C 46` on the clipboard; from the ASCII
  pane, the characters. **Paste** in the hex pane takes hex digit pairs; other
  text is refused and the status bar says "Clipboard is not hex".
- **Find** asks for hex bytes (`7F 45 4C` or `7f454c`) or text in double quotes
  (`"ELF"`). It searches forward from after the selection and wraps to the
  start; the match is selected. **Find Next** (F3) repeats it.
- **Go To** asks for a hex offset (`1F0` or `0x1F0`), up to the end of the file.
- **Status bar**: `Offset 0x1F0 (496) | 0x7F 127 | Sel 12 | OVR | 4096 bytes`;
  the byte part is blank at the end of the data, `Sel` shows with a selection.
- **Exit**, New, Open and the close box ask to save unsaved changes. Save
  writes the file in place (truncate and write).
