# Frotz

## What it does

Plays text adventures (Z-machine story files) in a window. It is the window version of
[dfrotz](../shell/dfrotz.md), on the same Frotz interpreter, with a screen made for it: a
status line or upper window at the top, the story's text below with a scrollbar, and your
command typed at the end of the text.

```
frotz [STORY|DIR]
```

`STORY` is a Z-code file (`.z1`-`.z5`, `.z7`, `.z8`, or a `.zblorb` file). The stories that
ship with the system are in `/sys/zcode/`: `frotz /sys/zcode/zork1.z3`. With no argument the
window shows a list of the stories in `/sys/zcode/` (the Start menu's Emulators > Frotz does
the same); `frotz DIR` lists the stories of that folder instead. The window is titled "Frotz"
while you choose and "Frotz - name" in a game, the file's name without its extension.

## How to use it

### The story list

Pick a story with the arrow keys and Enter, or double-click it; Esc or the close box quits.
The list shows each story's title, sorted by title. Titles come from a file `zcode.txt` in the
same folder, one story per line:

```
# FILE TITLE...
zork1.z3 Zork I: The Great Underground Empire
905.z5 9:05
```

Blank lines and lines starting with `#` are skipped. A line without a title, with a name over
63 characters or a title over 95, is skipped and reported on standard error
(`frotz: zcode.txt:LINE: ...`). A story with no line shows its file name. The list takes the
files with the extensions `.z1`-`.z8`, `.zblorb` and `.zlb`, up to 64 of them.

A missing or unreadable file, or a file that is not a story, is reported on standard error
and in a box, and `frotz` exits with status 1. Version 6 stories (pictures, mouse, several
windows of graphics) are refused the same way. Usage errors exit with status 2.

### Playing

Type your command and press Enter. The line editor takes:

| Key | Does |
|---|---|
| Left, Right, Home, End | move the caret |
| Backspace, Delete | delete before and after the caret |
| Up, Down | the last 20 commands (Down past the newest gives an empty line) |
| Page Up, Page Down, the wheel | scroll back through the story's text |

The text you typed stays in the story's text above. The last 2000 wrapped lines are kept; the
view returns to the bottom when you type. There is no `[MORE]` prompt: the text just scrolls.

A story that asks for a single key (a menu, "press any key") gets the next key you press,
including the arrows and F1-F12. A story with a timed input (a clock that ticks while you
think) works: the command you are typing stays where it is while the story prints.

### Selecting, copying and pasting

Drag with the mouse over the story's text to select it; double-click selects a word. The
selection is copied to the clipboard when you let go (Edit > Copy, Ctrl+C, copies it again).
It follows its words when the window is resized or the font changes, and goes away when you
click elsewhere, when new text is printed into the line it ends in, or when the story's
history drops its text. The status bar and the line you are typing cannot be selected.

Edit > Paste (Ctrl+V) types the clipboard's first line into the command line, while the story
is waiting for a command; control characters and characters the story cannot read are left
out.

When the story ends the window stays open with its last text until you close it.

The window can be resized and its theme changed (View > Theme...: colors, font, margin, spacing): the text rewraps and the
story is told the new size. Games that draw a status bar or a title box in the upper window
keep it at the top, over the first rows.

### Saved games and transcripts

When the story saves or restores, a file dialog opens at `~/zsaves/STORY.qzl` (the folder is
created on first use; `/sd/zsaves` when there is no home folder). Saves are in the Quetzal
format, so they also load in other interpreters. Cancel tells the story that the save failed,
and it says so. The story's own `script` command writes a transcript the same way
(`STORY.txt`), and `recording`/`replay` use `.rec` files.

### What is not supported

- Version 6 stories.
- Pictures (Blorb graphics) and sampled sound; sound effects 1 and 2 are the system's beep.
- The mouse and menus a story may ask for.
- The game's preferences file (the story is told there is none).

### Settings

`frotz.text_theme` in the [configuration](../../configuration.md) names the [text
theme](../../text-themes.md) (default `dark`); View > Theme... sets it. A color the story asks
for stays; the theme gives the default colors, the font, the margin, the spacing and the colors
of bold and italic text.

## Keys

| Menu | Items |
|---|---|
| File | Open Story... (a file dialog; starts another `frotz` window), Restart, Save..., Restore..., Quit |
| Edit | Copy, Paste |
| View | Font... |

Restart, Save... and Restore... type the story's own command (`restart`, `save`, `restore`)
for you, and only while the story is waiting for a command. Quit, like the window's close box,
asks "Quit? Unsaved progress is lost.".
