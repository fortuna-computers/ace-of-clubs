# CHIP-8

## What it does

`chip8` runs programs for the CHIP-8 virtual machine and its two successors,
SUPER-CHIP and XO-CHIP: the games of the 1970s and 80s (Pong, Space Invaders,
Tetris, Brix) and modern homebrew. It runs in a 320x240 game window; Ctrl+Enter
switches to full screen (see [game](game.md)). The ROMs that ship with the
system are in `/sys/chip8/`, the test suite for emulators in `/sys/chip8/tests/`.

## How to use it

```
chip8 [-m chip8|schip|xochip] [-s IPF] [-q QUIRKS] [-t FRAMES] [-v] ROM
```

| Option | Does |
|---|---|
| `-m MODE` | The variant. Without it the extension decides: `.sc8` is SUPER-CHIP, `.xo8` XO-CHIP, anything else CHIP-8. |
| `-s IPF` | Instructions per frame (60 frames a second), 1 to 50000. Default: 15 in CHIP-8, 30 in SUPER-CHIP, 1000 in XO-CHIP. |
| `-q QUIRKS` | A comma list of `+name` or `-name` changing the mode's quirks (below). |
| `-t FRAMES` | No window: run that many frames with no keys, print the screen as text, exit. |
| `-v` | At exit, print to the error output the frames drawn and the largest frame's rectangles. |

Run it from a shell, or start `/sys/wm/chip8 ROM` from the Start menu's command
box. It needs the window manager (except with `-t`); without it, it prints
`chip8: can't reach the window manager: <reason>` and exits with status 1.

Exit status: 0 normally; 1 when the ROM can't be read or is too big for the mode
(`chip8: PATH: <reason>`), the window manager is missing, or (with `-t`) the program
stopped on an error; 2 for a usage error. A program that stops on an error (a bad
opcode, a stack error) keeps its window and shows the error in the status line.

## Keys

The CHIP-8 keypad is the keys' positions on the left of the keyboard:

| 1 2 3 4 | | 1 2 3 C |
|---|---|---|
| **Q W E R** | becomes | **4 5 6 D** |
| **A S D F** | | **7 8 9 E** |
| **Z X C V** | | **A 0 B F** |

| Key | Does |
|---|---|
| F5 | Reset: load the ROM again with the same options |
| F6, F7 | Halve, double the instructions per frame |
| F8 | Pause or resume (timers and sound stop too) |
| Ctrl+Enter | Window or full screen |
| Esc | Quit |

The line at the bottom shows the ROM, the mode, the instructions per frame and
`PAUSED`.

## Modes and quirks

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

## The `-t` mode

`chip8 -t FRAMES ROM` runs without a window, with a fixed random seed and no keys, then
prints the screen: one line per row, `#` for a lit pixel (in XO-CHIP the plane number
1-3), `.` for dark. In CHIP-8 mode it prints 32 rows of 64, otherwise 64 rows of 128. The
board tests use it to check the test-suite ROMs.

## Limits

- SUPER-CHIP's saved flags (`FX75`, `FX85`) live only while the program runs.
- XO-CHIP's sound pattern is approximated by one square wave at the pattern's pitch.
- A frame that changes the whole screen (clear, scroll) takes longer to reach the card
  and may drop the frame rate; `-v` shows the largest frame.
