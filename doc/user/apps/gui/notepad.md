# Notepad

A plain-text editor, after Windows' Notepad. Open it from the Start menu
(**Notepad**) or from a terminal:

```
notepad [file]
```

A `file` that doesn't exist opens an empty window that will create it when you
save. With no argument the window is titled "Untitled".

The title is "name - Notepad", with a `*` in front while there are unsaved
changes (undoing back to the saved text does not clear it).

## Menus and keys

| Menu | Items |
|---|---|
| File | New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As (Ctrl+Shift+S), Exit |
| Edit | Undo (Ctrl+Z), Redo (Ctrl+Y), Cut (Ctrl+X), Copy (Ctrl+C), Paste (Ctrl+V), Delete, Select All (Ctrl+A) |
| Format | Word Wrap |
| View | Status Bar |
| Help | About |

Find, Find Next (F3), Find Previous (Shift+F3), Replace (Ctrl+H), Go To
(Ctrl+G), Time/Date (F5) and Font are in the menus but greyed for now.

New, Open, Exit and the close box ask "Save changes to name?" when there are
unsaved changes. Save on an untitled text works as Save As. Open and Save As
use the file dialog, which lists `*.txt` files or all files.

Word Wrap (on) and Status Bar (on) are checked items. The status bar reads
`Ln 12, Col 5 | LF | UTF-8`: the line and column of the cursor (the column
counts characters, not bytes), and the file's line endings.

## Limits

- Files up to 64 KB. A bigger one is refused with a message and an empty
  window opens (use `vi` for those).
- UTF-8 only. A file with invalid UTF-8 or a NUL byte is refused ("not a text
  file (byte N)"); nothing is converted.
- Line endings follow the first line of the file: a file with CRLF is shown
  without the `\r`s and saved back with CRLF (every line, even one that had a
  lone LF). New files use LF.
- A file is saved in place (truncated and rewritten); an error shows a box
  naming the file.
