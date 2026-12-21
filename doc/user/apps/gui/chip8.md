# CHIP-8

## What it does

`chip8` runs programs for the CHIP-8 virtual machine and its two successors,
SUPER-CHIP and XO-CHIP: the games of the 1970s and 80s (Pong, Space Invaders,
Tetris, Brix) and modern homebrew. It runs in a 320x240 game window; Ctrl+Enter
switches to full screen (see [game](game.md)). The ROMs that ship with the
system are in `/sys/chip8/`, the test suite for emulators in `/sys/chip8/tests/`.

## How to use it

```
chip8 [-m chip8|schip|xochip] [-s IPF] [-q QUIRKS] [-t FRAMES] [-v] [ROM|DIR]
```

Without a ROM, `chip8` shows the list of the ROMs in `/sys/chip8/` (see "The list"); with a
folder, it lists that folder (for example `chip8 /sd/chip8`).

| Option | Does |
|---|---|
| `-m MODE` | The variant. Without it the folder's index line (below) or the extension decides: `.sc8` is SUPER-CHIP, `.xo8` XO-CHIP, anything else CHIP-8. |
| `-s IPF` | Instructions per frame (60 frames a second), 1 to 50000. Default: the index line's, else 15 in CHIP-8, 30 in SUPER-CHIP, 1000 in XO-CHIP. |
| `-q QUIRKS` | A comma list of `+name` or `-name` changing the mode's quirks (below). |
| `-t FRAMES` | No window: run that many frames with no keys, print the screen as text, exit. |
| `-v` | At exit, print to the error output the frames drawn and the largest frame's rectangles. |

Run it from a shell, from the Start menu's Emulators submenu, or by opening a `.ch8`, `.sc8` or `.xo8` file in [Files](files.md); or start `/sys/wm/chip8 ROM` from the Start menu's command
box. It needs the window manager (except with `-t`); without it, it prints
`chip8: can't reach the window manager: <reason>` and exits with status 1.

Exit status: 0 normally; 1 when the ROM can't be read or is too big for the mode
(`chip8: PATH: <reason>`), the window manager is missing, or (with `-t`) the program
stopped on an error; 2 for a usage error. A program that stops on an error (a bad
opcode, a stack error) keeps its window and shows the error in the status line.

### The list

Up and Down (Page Up, Page Down) move, Enter plays the ROM in the same window, Esc in a
game goes back to the list and Esc in the list quits. The last line, **Tests...**, lists
the test suite in `/sys/chip8/tests/`; Esc there goes back. Titles come from the folder's
index, else they are the file names; the list is sorted by title and shows `.ch8`, `.sc8`
and `.xo8` files only.

### The folder index `chip8.txt`

A file `chip8.txt` in a ROM's folder gives each ROM its title and settings, whether it is
started from the list, from Files or as `chip8 FOLDER/ROM`. One line per ROM:

```
FILE MODE IPF QUIRKS TITLE...
```

`MODE` is `chip8`, `schip` or `xochip`; `IPF` a number (1 to 50000); `QUIRKS` a `-q` list
such as `+vblank,-clip`; each can be `-` for the default (mode by extension, the mode's
speed and quirks). The title is the rest of the line. Blank lines and lines starting with
`#` are skipped. A bad line is reported on the error output (`chip8: chip8.txt:LINE: why`)
and skipped. `-m`, `-s` and `-q` on the command line win over the index; `-q` is applied on
top of the index's quirks.

### Modes and quirks

The three variants differ in screen (CHIP-8 64x32; SUPER-CHIP and XO-CHIP up to
128x64), instructions and a few details where interpreters disagree, called quirks.
Each mode starts with the quirks the
[test suite](https://github.com/Timendus/chip8-test-suite) expects of it
(CHIP-8: the COSMAC VIP; SUPER-CHIP: SUPER-CHIP 1.1; XO-CHIP: Octo). Change one with
`-q` when a game misbehaves, for example `-q +vblank,-clip`:

| Name | When on |
|---|---|
| `vfreset` | `8XY1`, `8XY2`, `8XY3` set VF to 0 |
| `memory` | `FX55` and `FX65` leave I at I + X + 1 |
| `vblank` | A sprite draw ends the frame's instructions (display wait) |
| `clip` | Sprites clip at the screen edges (off: they wrap) |
| `shift` | `8XY6` and `8XYE` shift VX in place (off: VY into VX) |
| `jump` | `BNNN` is `BXNN`: jumps to XNN + VX (off: NNN + V0) |

XO-CHIP draws with four colors (two bit planes); they are white, orange and red on
black.

### The `-t` mode

`chip8 -t FRAMES ROM` runs without a window, with a fixed random seed and no keys, then
prints the screen: one line per row, `#` for a lit pixel (in XO-CHIP the plane number
1-3), `.` for dark. In CHIP-8 mode it prints 32 rows of 64, otherwise 64 rows of 128. The
board tests use it to check the test-suite ROMs.

### Limits

- SUPER-CHIP's saved flags (`FX75`, `FX85`) live only while the program runs.
- XO-CHIP's sound pattern is approximated by one square wave at the pattern's pitch.
- A frame that changes the whole screen (clear, scroll) takes longer to reach the card
  and may drop the frame rate; `-v` shows the largest frame.

## Keys

The CHIP-8 keypad is the keys' positions on the left of the keyboard:

| 1 2 3 4 | | 1 2 3 C |
|---|---|---|
| **Q W E R** | becomes | **4 5 6 D** |
| **A S D F** | | **7 8 9 E** |
| **Z X C V** | | **A 0 B F** |

| Key | Does |
|---|---|
| F1 | Show the keys: the pad with the PC key of each cell, and this table; any key closes it and the game goes on |
| F5 | Reset: load the ROM again with the same options |
| F6, F7 | Halve, double the instructions per frame |
| F8 | Pause or resume (timers and sound stop too) |
| Ctrl+Enter | Window or full screen |
| Esc | Back to the list when the game came from it, else quit |

The line at the bottom shows the ROM, the mode, the instructions per frame and
`PAUSED`, and `F1 keys` at its right end.

CHIP-8 draws sprites by XOR, so a moving sprite is erased and drawn again and blinks on a real
machine. The window shows a pixel lit if it is lit now or was lit in the previous frame, so a
pixel that goes off stays visible for one more frame (1/60 s) and the picture is steadier.
