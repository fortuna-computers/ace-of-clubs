# File Manager

Browse the files on the computer, open them, make folders, rename and delete.
Open it from the Start menu (**File Manager**), or from a shell:

```
files [folder]
```

With no folder it starts in `/sd` (in `/` when there is no SD card). A folder that
does not exist is an error (exit 1); more than one argument is a usage error
(exit 2).

## The window

On the left a tree of folders, one root per volume (`sys`, `sd`); a folder opens
with its `[+]` box and is read only then. On the right the contents of the
selected folder: folders first (their names end in `/`), then files, each group
in alphabetical order without regard to case. Files starting with a dot are
shown. The title is the folder's path. The bar at the bottom says how many items
the folder holds, how many are selected, or the name and size of the one file
selected (B, KB or MB).

The window does not watch the file system: it reads a folder again after its own
changes and when you choose **View**, **Refresh** (`F5`).

## Opening

Enter or a double-click opens the selected entry:

- a folder: the list shows it and the tree follows;
- a file: a program opens it, chosen by a built-in table:
  - an ELF program runs in a terminal window (`/sys/term`);
  - a file with the extension `.txt`, `.md`, `.c`, `.h`, `.lua`, `.conf`, `.ini`,
    `.menu`, `.sh` or `.shrc` opens in `/sys/notepad`;
  - any other file opens in the text editor unless its first 512 bytes hold a
    zero byte, then in the hex editor (`/sys/hexedit`).

If that program does not exist the window says so (for now Notepad and the hex
editor are not built). With several files selected, **Open** opens each one.

## Keys and menus

| Menu | Item | Key |
|---|---|---|
| File | Open | Enter |
| File | New Folder | Ctrl+Shift+N |
| File | Rename | F2 |
| File | Delete | Del |
| File | Close | Ctrl+W |
| Edit | Cut, Copy, Paste | Ctrl+X, Ctrl+C, Ctrl+V (not working yet: greyed) |
| Edit | Select All | Ctrl+A |
| View | Up | Backspace |
| View | Refresh | F5 |

Tab moves between the two panes. The commands act on the pane that has the
keyboard: the selected rows of the list, or the selected folder of the tree. A
right click opens a context menu with the commands that apply (on empty list
space: Paste, New Folder and Refresh).

## New Folder, Rename and Delete

**New Folder** and **Rename** ask for a name in a box. An empty name, `.`, `..`
or a name with a `/` is refused, and so is a name already in use. **Delete**
asks for confirmation, then removes the files and folders (everything inside a
folder too). There is no recycle bin. A long delete runs while the window stays
usable; the status bar says "Deleting..." and the changing commands are greyed.
A failure stops it and an error box names the file and the reason; what was
already deleted stays deleted.

## Read-only places

`/` and everything under `/sys` is never changed: New Folder, Rename and Delete
are greyed there. A volume's own folder (`/sd`) can't be renamed or deleted.
