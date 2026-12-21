# Notepad

## What it does

A plain-text editor, after Windows' Notepad. Open it from the Start menu
(**Accessories**, **Notepad**) or from a terminal:

```
notepad [file]
```

A `file` that doesn't exist opens an empty window that will create it when you
save. With no argument the window is titled "Untitled".

The title is "name - Notepad", with a `*` in front while there are unsaved
changes (undoing back to the saved text does not clear it).

## How to use it

### Limits

- Files up to 64 KB. A bigger one is refused with a message and an empty
  window opens (use `vi` for those).
- UTF-8 only. A file with invalid UTF-8 or a NUL byte is refused ("not a text
  file (byte N)"); nothing is converted.
- Line endings follow the first line of the file: a file with CRLF is shown
  without the `\r`s and saved back with CRLF (every line, even one that had a
  lone LF). New files use LF.
- A file is saved in place (truncated and rewritten); an error shows a box
  naming the file.

## Keys

| Menu | Items |
|---|---|
| File | New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S), Save As (Ctrl+Shift+S), Exit |
| Edit | Undo (Ctrl+Z), Redo (Ctrl+Y), Cut (Ctrl+X), Copy (Ctrl+C), Paste (Ctrl+V), Delete, Find (Ctrl+F), Find Next (F3), Find Previous (Shift+F3), Replace (Ctrl+H), Go To (Ctrl+G), Select All (Ctrl+A), Time/Date (F5) |
| Format | Word Wrap |
| View | Theme, Status Bar |
| Help | About |

### Find, replace, go to

- **Find** opens the Find dialog (Find what, Match case, Whole word, Wrap
  around, Up/Down). If a short one-line text is selected, it fills "Find what".
  A match is selected; with none, a box says `Cannot find "text"`.
- **Find Next** (F3) and **Find Previous** (Shift+F3) repeat the last search
  from the selection (Find Previous searches backward). With no search made
  yet they open the Find dialog.
- **Replace** (Ctrl+H) has Find Next, Replace and Replace All. Replace changes
  the selection if it is exactly a match, then finds the next one. Replace All
  is one undo step and reports the count; a result over 64 KB is refused.
  Replace searches down only.
- **Go To** (Ctrl+G) asks for a line number. It is greyed while Word Wrap is on.
- **Time/Date** (F5) inserts `HH:MM YYYY-MM-DD` (local time) over the selection.
- **Theme** (View menu) picks the colors, font, margin and line spacing of the text: see [text themes](../../text-themes.md). The font is part of the theme.

Whole words are runs of ASCII letters, digits, `_` and any non-ASCII
character. Without Match case, only ASCII letters fold.

Word Wrap and Status Bar are saved in `system.conf`'s `[notepad]`
section (`wrap`, `statusbar`; see
[configuration](../../configuration.md)) and used at the next start.

New, Open, Exit and the close box ask "Save changes to name?" when there are
unsaved changes. Save on an untitled text works as Save As. Open and Save As
use the file dialog, which lists `*.txt` files or all files.

Word Wrap and Status Bar are checked items (both on by default). The status bar reads
`Ln 12, Col 5 | LF | UTF-8`: the line and column of the cursor (the column
counts characters, not bytes), and the file's line endings.
