# IDE

## What it does

A programming environment for Lua and [Teal](../../../developer/lua/teal.md): a project folder's files in a tree on the
left, the open files in tabs of a code editor on the right. From a terminal:

```
ide [folder]
```

A project is a folder. With a folder, the IDE opens it and the title is
"name - IDE"; without one it opens the project named by `[ide] reopen = 1`
(the newest recent one, if it still exists) or shows the start pane. It is
also in the Start menu (**Programming**, **IDE**). Edit > Settings changes how it looks and behaves (see Settings below).

```
ide /sd/games/snake
```

More than one argument prints the usage and exits with status 2; a folder
that doesn't exist, or a file, is an error (status 1).

## How to use it

### Projects

With no project open the window shows the **start pane**: the recent
projects (Enter or a double-click opens one) and the buttons **New
Project...** and **Open Project...**.

The **Project** menu:
- **New Project...**: pick the parent folder, then a dialog asks the name (not
  empty, no `/`, not an existing folder) and the **Language**, Lua (the default)
  or Teal. The IDE makes the folder with a `main.lua` that prints
  `Hello from <name>!` (Teal: a `main.tl` that does it through a typed function),
  opens the project and opens that file. If it can't (under `/sys`, a full card) it says why and leaves
  nothing behind.
- **Open Project...**: pick a folder. Opening one while another is open closes
  the first (it may ask to save).
- **Recent**: the last 8 projects, in `[ide] recent1` ... `recent8`. A folder
  that is gone gives "Folder not found" and is dropped from the list.
- **Close Project**: back to the start pane.

A project is only its folder: the IDE keeps no file in it. Closing a project
(also by opening another one, Exit or the window's close box) asks to save the
changed files. Which files were open and which folders were expanded is not
remembered; a project reopens with an empty tab strip. The one thing a
project must have is a `main.lua` or a `main.tl` in its folder: **Run** runs
it (see Running).

### The tree

The project folder is the top node, open. Folders come first, then files,
each sorted by name; names starting with `.` are hidden. A folder's contents
are read when it opens. A single click or the arrow keys select a file;
**Enter** or a double-click opens it in a tab. View > Refresh Tree reads the
open folders again (files changed by other programs show up then).

Right-click a node for:
- **New File**, **New Folder**: in the selected folder (or the selected
  file's folder); they ask for the name. A new file opens in a tab.
- **Rename**: asks for the new name; a name already in use is refused. An open file's tab follows.
- **Delete**: asks first. A folder must be empty ("Folder not empty"
  otherwise); a deleted file's tab closes without asking.

The divider between the tree and the tabs can be dragged.

### Tabs and the editor

Each open file has a tab; opening it again switches to its tab. Two open
files with the same name show "name - folder/". `.lua` files are highlighted
as Lua, `.tl` files (and `.d.tl`) as Teal (types in their own color, `record`,
`enum` and `interface` blocks fold), `.c` and `.h` as C; other text files are plain. Bytes that aren't
UTF-8 further in become `�`, with a warning.

**Markdown** (`.md`, `.markdown`): `[ide] md_open` = `ask` (default), `editor`
or `viewer`. Ask shows "Open name in the viewer? (No: the editor)" with Yes,
No and Cancel. The viewer is read-only; a link to another `.md` file opens it
in a new viewer tab, `#anchor` links scroll, other links do nothing. Edit >
**Open in Editor** opens the same file in a code-editor tab (a file may have
both). When a project reopens, Markdown tabs open in the editor unless
`md_open` is `viewer`.

**Binary files** (a NUL byte or bytes that aren't UTF-8 at the start) open in
a read-only hex view; the status bar shows `Offset 0x1A2 | Binary (read-only)`.

The editor is the system's code editor: line numbers, auto-indent, bracket
matching, folding, undo. A dot on a tab marks unsaved changes. **Save**
writes the file in place. Closing a tab (its × box, the middle button, or
Ctrl+W), or the window, asks "Save changes to name?" for each unsaved file;
Cancel stops the close.

The status bar shows `Ln 12, Col 5 | Lua | Modified` (a Markdown viewer: `Markdown (viewer)`).

### Go to Definition

**Ctrl+click** on a name in a Lua or Teal file, or **F12** (Edit > Go to Definition) with the
cursor on it, opens the file where it is defined, at that line and column. Other file kinds do
nothing (the menu item is grey).

The answer comes from Teal's type checker, run in the background on the file by
`/sys/lualib/tl_refs.lua` (scopes, `require`d modules, record fields and methods; a definition in
a `.d.tl` file opens the declaration). The first click in a file shows **Indexing...** in the
status bar while it runs (a few seconds on the board); the jump follows when it ends, unless you
click somewhere else meanwhile. Its answers are kept per file, and dropped when any file is saved,
reloaded, renamed or deleted, or the project closes.

When the checker fails, or knows nothing at the position, a **text scan** answers instead: the
nearest definition above the position in this file, then the first one in the project's other
`.lua`, `.tl` and `.d.tl` files (sorted by path), then one below the position in this file. It
finds `local function f`, `function f`, `function M.f` / `M:f`, `local f` (also in a list),
`f = ...`, `local`/`global` `record`, `enum`, `type` and `interface`, `global f`, and `f:` or
`f =` fields inside a `record` body; comments and long strings are skipped. A tab with unsaved
changes always uses the scan (the checker reads the file from disk). Nothing found: the status bar
says "No definition found for f".

### Running

**Run** (F5, or the toolbar button) runs the project in the project folder, with
no arguments. A folder with a `main.tl` is a Teal project: Run first builds the `.tl`
files that changed since the last build to `.compiled/` (a `.lua` per `.tl`, in the
same sub-folders, and a `.compiled/.gitignore`), type-checking them as
[tl](../posix/tl.md) does, then runs `.compiled/main.lua`; `require` finds the other
built files there. When a [RAM drive](../shell/ramdisk.md) is mounted at `/tmp`, the
build goes to `/tmp/ide/<project path>/` instead (project `/sd/games/foo` builds
into `/tmp/ide/sd/games/foo/`), which saves SD card writes; it is empty after a reboot,
so the first Run then rebuilds everything. Without a RAM drive Run uses `.compiled/`.
Plain `.lua` files of the project still load, and plain `.lua` files of the project still load. A file is rebuilt when
its `.lua` is missing or older. When nothing changed the compiler is not loaded, so
the second Run starts at once. A type or syntax error stops the run
with `[build failed]` (the files that are fine are still built). Editing a file does not
re-check a `main.tl` that requires it: use Check. Otherwise
the folder's `main.lua` runs with Lua (`/sys/sh/lua`, or the program named by
`[ide] lua`); `main.tl` wins when both exist. When the folder has neither, nothing runs and a box says "Can't run:
<name> has no main.lua or main.tl"; the current tab's file is not run instead.

The program's output appears in the **output pane** under the tabs, which
shows on the first Run (View > Output, Ctrl+J, shows or hides it). Its header
row says "Output", and the **x** button at its right hides it. It is a
terminal: colors work, `io.read` reads what you type in the pane, Ctrl-C
interrupts. Standard output and standard error are merged. Drag the bar above
the pane to change its height; `[ide] output_height` (default 120, at least 48)
keeps it.

Before each run, Run saves every modified tab (`[ide] save_before_run`,
default 1) and clears the pane (`[ide] clear_output`, default 1; else a blank
line is left). The pane starts with `▶ main.lua` (or `▶ main.tl`) and ends with `[exited N]` (N
is the exit status), `[build failed]` (Teal) or `[stopped]` after Stop.

**Stop** (Shift+F5) hangs the terminal up; a program still alive 2 seconds
later gets SIGHUP, and 2 seconds after that SIGKILL. Run while a program runs asks "Restart it?". Closing the
project or the IDE stops the program without asking.

When a Run, Check or Build ends with a nonzero status and its output holds an
error location (`main.lua:3:`, or Teal's `main.tl:3:5:`), the status bar adds
`Error: main.lua:3` and **Go to Error** (F4) opens that file at that line, and
at the column when there is one (a path outside the project opens too). A
location in `.compiled/x.lua` or in the RAM build folder (a runtime error of a Teal project) opens `x.tl`
at the same line. The
first location in the output is the one kept, except that a line starting with
`lua: ` (the error that stopped the program) wins over the lines before it.

You can also **Ctrl+click** a location in the output pane: the file opens at that
line (and column) as with F4, whichever location is under the click, or the nearest one
to its left on that line (a line may hold two). It works on any line of the output,
also after the status bar's error is gone, and clicking text with no location does
nothing.

#### Teal: Check and Build to Lua

**Check** (Ctrl+F7) runs `tl check` on every `.tl` file of the project, `.d.tl`
included (all folders, except the ones whose name starts with `.`), sorted by
path, in the output pane. It ends with `[check passed]` or `[check failed]`.
**Build to Lua** builds every `.tl` file (not the `.d.tl` ones) to `.compiled/` (always, RAM drive or not), as Run
does but without looking at times, and ends with `[build done]` or `[build failed]`;
the tree is refreshed. Errors are reported for each file and the others are still
built. A project with no `.tl` file gets "No Teal files." in the pane.

Both save the modified tabs first (as Run, by `[ide] save_before_run`), and
both are greyed while a program runs. Check on a project with no `.tl` file gets "No
Teal files in this project."; one `tl check` takes at most 38 files, so a bigger
project gets "Too many .tl files (N, at most 38)." and nothing runs.

### Git

When the project folder holds a `.git` folder (a repository made with `git
init` or `git clone`, see [git](../shell/git.md)), the **Git** menu works and
the toolbar adds **⇡ Commit+Push** and **⇣ Pull**. In any other folder the
menu items are grey and the two buttons are hidden. The IDE runs
`/sys/sh/git` in the output pane, as Run does, so git's own messages show
there, and a login prompt for an HTTPS remote (no matching line in
`~/.git-credentials`) is answered by typing in the pane.

- **Commit + Push** (Ctrl+Shift+K) saves every modified tab, then checks
  `git status --porcelain`: with no changes a box says "Nothing to commit."
  Otherwise it asks for the commit message (an empty one is refused) and
  runs, in order, `git add -A`, `git commit -m MESSAGE` and `git push`. Each
  command starts only when the one before succeeded; the pane ends with
  `[exited 0]`, or `[git failed: STEP, exit N]` naming the command that
  failed (for example a push the remote rejected).
- **Pull** (Ctrl+Shift+L) saves every modified tab (when one can't be saved
  it stops) and runs `git pull`. When it ends, the tree is read again, every
  open tab whose file changed on disk is loaded again, and when the pull left
  conflicts (`git pull` exits 1, `UU` and the like in `git status`) each
  conflicted file opens in a tab, with git's conflict markers. Fix them, then
  Commit + Push makes the merge commit.
- **Status** (Git menu only) runs `git status` in the pane.

A Git item while a program runs asks "Stop the program?"; Yes stops it and
the Git item goes on once it has ended. Git items are not settings: the
path of `git` is fixed.

### Settings

Edit > Settings... opens a dialog with five pages. **OK** checks the values,
writes the ones that changed to the `[ide]` section of `system.conf` and applies
them to the open editors and the window at once (a bad value, such as a tab width
of 99 or an interpreter that is not a file, shows a box and the dialog stays; with
no SD card the write fails and nothing changes). **Cancel** drops everything.
**Restore Defaults** resets the widgets of the page showing. A bad value in
`system.conf` is reported on stderr, naming the key, and the default is used.

| Page | Setting | Key (default) |
|---|---|---|
| Editor | Font (Change...: the font dialog) | `font` (0; a built-in font 0-4 or the path of an `.fvf` file) |
| | Tab width | `tab_width` (4, 1-16) |
| | Insert spaces for Tab | `tab_spaces` (yes) |
| | Vi mode (the status bar shows the mode) | `vi` (no) |
| | Auto-indent | `auto_indent` (yes) |
| | Line numbers | `line_numbers` (yes) |
| | Highlight matching brackets | `brackets` (yes) |
| | Code folding | `folding` (yes) |
| Colors | A color for each syntax class (none: the default) | `color_normal`, `color_keyword`, `color_builtin`, `color_string`, `color_number`, `color_comment`, `color_operator`, `color_heading`, `color_emphasis`, `color_code`, `color_link`, `color_type` (0-15; unset) |
| Layout | Tree on the left or right (from the next start) | `tree_side` (left) |
| | Toolbar, Status bar | `toolbar`, `statusbar` (yes) |
| | Output height in pixels | `output_height` (120, 48-1024) |
| Run | Save all files before Run | `save_before_run` (yes) |
| | Clear the output at each run | `clear_output` (yes) |
| | Lua interpreter | `lua` (`/sys/sh/lua`) |
| Files | Markdown files open in: Ask each time, The editor, The viewer | `md_open` (`ask`, `editor`, `viewer`) |
| | Reopen the last project at start | `reopen` (no) |

Yes/no keys also read `1`, `0`, `on`, `off`, `true` and `false`. Keys with no
page: `tree_width` (160, 80-1024; saved when you drag the bar between the tree
and the tabs), `width` and `height` (the window's size, saved on exit) and
`recent1` to `recent8` (the Recent list). The background color of the editor
is not a setting.

The window's size is kept in `[ide] width` and `height` of `system.conf`.

## Keys

| Menu | Items |
|---|---|
| File | New File (Ctrl+N), Save (Ctrl+S), Save All (Ctrl+Shift+S), Close Tab (Ctrl+W), Exit |
| Edit | Open in Editor (a Markdown viewer tab), Undo (Ctrl+Z), Redo (Ctrl+Y), Cut, Copy, Paste, Select All, Find (Ctrl+F), Find Next (F3), Replace (Ctrl+H), Go to Line (Ctrl+G), Go to Definition (F12), Toggle Comment (Ctrl+/), Settings |
| View | Refresh Tree, Previous Tab (Alt+,), Next Tab (Alt+.), Output (Ctrl+J) |
| Project | New Project, Open Project, Recent, Close Project |
| Run | Run (F5), Stop (Shift+F5), Go to Error (F4), Check (Ctrl+F7), Build to Lua |
| Git | Commit + Push (Ctrl+Shift+K), Pull (Ctrl+Shift+L), Status |
| Help | About |

- **Alt+,** and **Alt+.** go to the previous and next tab, wrapping around.
- **Find** and **Replace** use the system's find dialog; a short selection
  fills "Find what". The search wraps around the file. Find Next repeats the
  last search, also in another tab.
- **Toggle Comment** adds or removes the language's line comment (`--` for
  Lua, `//` for C) on the selected lines.
- The toolbar has **New File** and **Save**, with a project open **Run** and **Stop**, and in a Git
  project **⇡ Commit+Push** and **⇣ Pull** (see Git above).
