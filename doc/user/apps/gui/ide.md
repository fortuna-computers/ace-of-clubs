# IDE

A programming environment for Lua: a project folder's files in a tree on the
left, the open files in tabs of a code editor on the right. From a terminal:

```
ide <folder>
```

The folder is the project; the title is "name - IDE". It is opened from the
Start menu too ("IDE"); opening a project from the window, running programs
and settings come later.

```
ide /sd/games/snake
```

With no folder the IDE prints its usage and exits with status 2; a folder
that doesn't exist, or a file, is an error (status 1).

## The tree

The project folder is the top node, open. Folders come first, then files,
each sorted by name; names starting with `.` are hidden. A folder's contents
are read when it opens. A single click or the arrow keys select a file;
**Enter** or a double-click opens it in a tab. View > Refresh Tree reads the
open folders again (files changed by other programs show up then).

Right-click a node for:
- **New File**, **New Folder**: in the selected folder (or the selected
  file's folder); they ask for the name. A new file opens in a tab.
- **Rename**: asks for the new name. An open file's tab follows.
- **Delete**: asks first. A folder must be empty ("Folder not empty"
  otherwise); a deleted file's tab closes without asking.

The divider between the tree and the tabs can be dragged.

## Tabs and the editor

Each open file has a tab; opening it again switches to its tab. Two open
files with the same name show "name - folder/". `.lua` files are highlighted
as Lua, `.c` and `.h` as C, `.md` as Markdown; other text files are plain.
Binary files (a NUL byte or bytes that aren't UTF-8 at the start) aren't
opened yet. Bytes that aren't UTF-8 further in become `�`, with a warning.

The editor is the system's code editor: line numbers, auto-indent, bracket
matching, folding, undo. A dot on a tab marks unsaved changes. **Save**
writes the file in place. Closing a tab (its × box, the middle button, or
Ctrl+W), or the window, asks "Save changes to name?" for each unsaved file;
Cancel stops the close.

The status bar shows `Ln 12, Col 5 | Lua | Modified`.

## Menus and keys

| Menu | Items |
|---|---|
| File | New File (Ctrl+N), Save (Ctrl+S), Save All (Ctrl+Shift+S), Close Tab (Ctrl+W), Exit |
| Edit | Undo (Ctrl+Z), Redo (Ctrl+Y), Cut, Copy, Paste, Select All, Find (Ctrl+F), Find Next (F3), Replace (Ctrl+H), Go to Line (Ctrl+G), Toggle Comment (Ctrl+/) |
| View | Refresh Tree, Previous Tab (Alt+,), Next Tab (Alt+.) |
| Project | greyed for now |
| Run | greyed for now |
| Help | About |

- **Alt+,** and **Alt+.** go to the previous and next tab, wrapping around.
- **Find** and **Replace** use the system's find dialog; a short selection
  fills "Find what". The search wraps around the file. Find Next repeats the
  last search, also in another tab.
- **Toggle Comment** adds or removes the language's line comment (`--` for
  Lua, `//` for C) on the selected lines.
- The toolbar has **New File** and **Save**; **Play** and **Stop** are greyed
  for now.

The window's size is kept in `[ide] width` and `height` of `system.conf`.
