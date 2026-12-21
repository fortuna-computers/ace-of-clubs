# File Manager

## What it does

Browse the files on the computer, open them, make folders, rename, delete,
copy and move.
Open it from the Start menu (**Accessories**, **File Manager**), or from a shell:

```
files [folder]
```

With no folder it starts in `$HOME` (then `/sd`, then `/` when there is no SD card). A folder that
does not exist is an error (exit 1); more than one argument is a usage error
(exit 2).

## How to use it

### The window

On the left a tree of folders, a `home` root first (your `$HOME`, shown only when it is a folder), then one root per volume (`sys`, `sd`, and `tmp` when there is a RAM drive). A folder under `$HOME` is always selected in the `home` branch, though `sd > home` shows it too; a folder opens
with its `[+]` box and is read only then. On the right the contents of the
selected folder, in three columns: **Name** (with an icon: a folder, or a file
whose picture says what opens it: a program (execute bit), text, binary, image, document
(`.md`), audio (`.wav .mp3 .mod .xm`), Z-code story or CHIP-8 ROM; the pictures are
placeholders), **Size** and **Modified** (date and
time; a folder has no size, a file in `/sys` no date). Folders come first, then
files, each group in alphabetical order without regard to case. Click a column header
to sort by it (an arrow shows the column and direction); click it again to reverse.
Folders always stay first, and files with no date go last. The order is not saved:
a new window starts sorted by name. Files starting
with a dot are shown. The title is the folder's path. The bar at the bottom says how many items
the folder holds, how many are selected, or the name and size of the one file
selected (B, KB or MB).

The window does not watch the file system: it reads a folder again after its own
changes and when you choose **View**, **Refresh** (`F5`). Refresh also reads the
list of drives again: the RAM drive (`/tmp`, shown with a memory-chip icon) or a
card that appeared or went away is added to or removed from the tree.

### Opening

Enter or a double-click opens the selected entry:

- a folder: the list shows it and the tree follows;
- a file: a program opens it, chosen by a built-in table:
  - a file with an execute bit (a program, or a script whose first line is `#!`) runs, whatever
    its name; an ELF file without it is data and opens in the hex editor (set the bit with
    `chmod +x` in a shell). A window program runs by itself; any other runs in a terminal window
    (`/sys/wm/term`). A window program is: a program that uses the widget library or the game
    library (they mark it), a script whose `#!` interpreter is such a program, or a script with a
    line `-- ace: gui` (Lua) or `# ace: gui` in its first 512 bytes;
  - a file with the extension `.txt`, `.c`, `.h`, `.lua`, `.conf`, `.ini`,
    `.menu`, `.sh` or `.shrc` opens in `/sys/wm/notepad`;
  - a file with the extension `.md` opens in the Markdown viewer (`/sys/wm/mdview`);
  - a file with the extension `.png`, `.jpg`, `.jpeg`, `.gif`, `.bmp`, `.fvb` or `.fvb.gz` opens in the
    [Image Viewer](imgview.md) (`/sys/wm/imgview`), which can hand an FVB file to the pixel editor;
  - a Z-code story (`.z1`-`.z8`, `.zblorb` or `.zlb`) opens in [Frotz](frotz.md) (`/sys/wm/frotz`);
  - a CHIP-8 ROM (`.ch8`, `.sc8` or `.xo8`) opens in [CHIP-8](chip8.md) (`/sys/wm/chip8`);
  - any other file opens in the text editor unless its first 512 bytes hold a
    zero byte, then in the hex editor (`/sys/wm/hexedit`).

If that program does not exist the window says so.
With several files selected, **Open** opens each one.

### New Folder, Rename and Delete

**New Folder** and **Rename** ask for a name in a box. An empty name, `.`, `..`
or a name with a `/` is refused, and so is a name already in use. **Delete**
asks for confirmation, then removes the files and folders (everything inside a
folder too). There is no recycle bin. A long delete runs while the window stays
usable; the status bar says "Deleting..." and the changing commands are greyed.
A failure stops it and an error box names the file and the reason; what was
already deleted stays deleted. Long jobs show a progress dialog (see below).

### Cut, Copy and Paste

A copied program keeps its execute bit. **Copy** and **Cut** remember the selected items (in a clipboard of the File
Manager only: not the text clipboard, and it is lost when the program ends);
**Paste** puts them in the folder shown. Copying a folder copies everything
inside it. Paste after Copy can be repeated; pasting a copy into its own folder
makes "Copy of name" (then "Copy (2) of name"...). Paste after Cut moves the
items and empties the clipboard; on the same volume (`/sd`, say) a move is
instant (a rename), between volumes it copies and then deletes. Cut and Paste in
the same folder do nothing. A folder can't be copied or moved into itself.

If an item with the same name is already in the folder, a box asks "Replace
it?": **Yes** replaces a file (a folder is merged: the files inside ask in turn),
**No** skips that item, **Cancel** stops the job. The first error stops it and
an error box names the file and the reason.

### Dragging

Press on selected rows, move the pointer 4 pixels and the rows are dragged. Drop
them on a folder in the tree or a folder row in the list (the target is
outlined). The same rule as Windows 95: inside one volume the rows are moved, to
another volume they are copied. Hold **Ctrl** to always copy, **Shift** to always
move. Nothing happens (no outline) over a read-only place, the rows' own folder,
a row being dragged, or a folder inside the dragged one; Esc cancels. Rows
dragged out of `/sys` are only copied. A collapsed tree folder under the pointer
opens after a second.

### The progress dialog

Copies, moves and deletes run while the window stays usable. A job that takes
more than half a second opens a dialog with the name being worked on and a
progress bar (by bytes; a delete counts items). **Cancel** (or Esc) stops it
after the current step and removes a partly written file; what was already done
stays done. While a job runs the status bar says "Copying...", "Moving..." or
"Deleting..." and the commands that change files are greyed.

### Read-only places

`/` and everything under `/sys` is never changed: New Folder, Rename and Delete
are greyed there. A volume's own folder (`/sd`) and `$HOME` itself can't be renamed or deleted.

## Keys

| Menu | Item | Key |
|---|---|---|
| File | Open | Enter |
| File | New Folder | Ctrl+Shift+N |
| File | Rename | F2 |
| File | Delete | Del |
| File | Close | Ctrl+W |
| Edit | Cut, Copy, Paste | Ctrl+X, Ctrl+C, Ctrl+V |
| Edit | Select All | Ctrl+A |
| View | Up | Backspace |
| View | Refresh | F5 |

Tab moves between the two panes. The commands act on the pane that has the
keyboard: the selected rows of the list, or the selected folder of the tree. A
right click opens a context menu with the commands that apply (on empty list
space: Paste, New Folder and Refresh).
