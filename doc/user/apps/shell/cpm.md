# cpm

Runs CP/M 2.2 in the terminal, on the RunCPM emulator (a Z80 and CP/M's BDOS written in C).

## Synopsis

```
cpm [-m MHZ]
```

## Description

`cpm` runs as fast as it can, or with `-m MHZ` at about the speed of a Z80 of that clock, a
whole number from 1 to 20 (see [Speed](#speed)); any other argument prints
`usage: cpm [-m MHZ]` and exits with 2. It
starts the emulator in the current terminal and shows CP/M's command prompt, `E0>`
(drive E:, user 0). The terminal is in raw mode while it runs: every key, Ctrl-C and
Ctrl-S included, goes to CP/M, and VT100/ANSI sequences pass through to the
[terminal window](../gui/term.md) or the UART. In a terminal window its look is the `cpm` [text theme](../../text-themes.md) (View > Theme... in that window; starts as `dark`). CP/M programs written for a VT100 or
ANSI terminal draw as they are; the arrow keys are translated (see below).

### Drives

| Drive | Where it is | Writable | What is on it |
|---|---|---|---|
| A: | `/sys/cpm/A` (the ROM disk) | no | CP/M's own tools, `EXIT`, Hi-Tech C |
| B: | `/sys/cpm/B` (the ROM disk) | no | languages: MBASIC, Turbo Pascal, `M80`, `L80` |
| C: | `/sys/cpm/C` (the ROM disk) | no | applications: WordStar, dBase II, SuperCalc 2 |
| D: | `/sys/cpm/D` (the ROM disk) | no | games |
| E: | `/sd/cpm/E` on the SD card, created on the first run | yes | your files; the start drive |
| F: to P: | `/sd/cpm/F` to `/sd/cpm/P` on the SD card, each one only if its folder exists | yes | yours |

`cpm` starts on E: (prompt `E0>`; A: when there is no SD card). CP/M's drive E: and
user 0 are the folder `E/0/` of the host folder, so E:'s files are
`/sd/cpm/E/0/NAME.EXT` (names in capitals). Use `B:` at the prompt to change drive, or
a prefix, as in `SAVE "A:T.BAS"`. To add a drive, create its folder
(`mkdir /sd/cpm/F`; `cpm` adds `F/0` itself). A drive with no folder does not exist;
selecting it prints CP/M's `Bdos Err on G: Select`.

Older versions kept the SD card's drive as B:. The first run finds `/sd/cpm/B` and no
`/sd/cpm/E`, renames it to `E` and prints `cpm: moved /sd/cpm/B to /sd/cpm/E (drive E:)`;
nothing is lost.

Writing to A: to D: (saving, creating, deleting, renaming) gives CP/M's own error,
`Bdos Err on A: R/O`; press a key and CP/M restarts at the prompt. Nothing is lost. Without
an SD card `cpm` starts on A: and says `cpm: no SD card, drive E: unavailable`.

The ROM drives are read-only, so save your work to E: (`SAVE "T.BAS"`, or
`PIP E:=B:NAME.EXT` to copy a file there).

**Finding programs.** Typing a program's name looks for it on the current drive, then on
A:, B:, C: and D: (user 0), in that order, so `WS` works from E:. A program that opens its
own files (WordStar's overlays, Turbo Pascal's messages, Zork's data file) and does not find them
on the current drive gets them from the drive it was loaded from.

### Programs

| Start with | Drive | What it is |
|---|---|---|
| `PIP`, `STAT`, `ED`, `ASM`, `LOAD`, `DDT`, `DUMP`, `SUBMIT`, `XSUB` | A: | CP/M 2.2's own tools |
| `C` | A: | Hi-Tech C 3.09 (compiler; `CPP`, `P1`, `ZAS`, `LINQ` are its stages, which it looks for on A:, with its headers and libraries) |
| `NSWEEP` | A: | NSWEEP 2.07, a file manager (copy, rename, erase, view; `X` leaves) |
| `MBASIC` | B: | Microsoft BASIC-80 5.21 (`SYSTEM` leaves it) |
| `TURBO` | B: | Turbo Pascal 3.01A |
| `M80`, `L80` | B: | Microsoft macro assembler and linker |
| `F83` | B: | F83 Forth 2.1.0, Laxen and Perry's Forth-83, with its source blocks (`BYE` leaves) |
| `WS` | C: | WordStar 4 (word processor) |
| `DBASE` | C: | dBase II 2.41 |
| `SC2` | C: | SuperCalc 2 (spreadsheet) |
| `ZORK1`, `ZORK2`, `ZORK3`, `HITCH` | D: | Infocom's Zork I-III and The Hitchhiker's Guide to the Galaxy |
| `ADVENTUR` | D: | Colossal Cave Adventure |
| `LADDER` | D: | Ladder, the 1982 platform game (keys 8, 2, 4, 6 move, Space jumps; `E` on its menu leaves) |
| `CATCHUM` | D: | CatChum, a Pac-Man-like game (keys 8, 2, 4, 6); start it on D: (`D:`, then `CATCHUM`): from E: it does not find its `CATCHUM.DAT`. It has no quit key: Ctrl-] leaves |
| `SARGON` | D: | Sargon Chess (1978); `N` to both its questions leaves |

`DIR A:` to `DIR D:` show the rest. `TYPE A:README.TXT` shows a short guide to the
drives and leaving. From the shell, `ls /sys/cpm/B/0` lists the same
files. The terminal window is the best place to run it: `Start` > `Emulators` > `CP/M`
opens `cpm` in one, and `CP/M (slow)` below it opens `cpm -m 4`, for games made for a slower
machine. For another speed, add a line to `/sd/etc/start.menu`:

```
[Emulators]
CP/M (2 MHz) = /sys/wm/term /sys/sh/cpm -m 2
```

### Characters above 127

Bytes 128 to 255 that a program writes to the console show as the IBM PC character set
(code page 437): line and block drawing, accented letters, symbols. Sargon Chess draws its
pieces with them. A program that wants the old 7-bit console calls BDOS 230 with 0x7F.
Typed keys are not converted: an accented letter reaches CP/M as its UTF-8 bytes.

### Line feed

A line feed a program sends without a carriage return before it moves the cursor down and
keeps the column, as on a CP/M terminal (`cpm` writes it as `ESC D`). Sargon Chess draws its
board this way.

### Leaving

Type `EXIT` at the prompt (RunCPM's `EXIT.COM`, on A:) to return to the shell. Ctrl-]
leaves at once, whatever CP/M is doing. Ctrl-C is CP/M's (it breaks a BASIC program or
restarts the command processor), so it does not stop `cpm`.

### Arrows and editing keys

CP/M programs do not know the sequences a VT100 sends for these keys, so `cpm` turns them
into the WordStar control keys, which WordStar, Turbo Pascal and SuperCalc use:

| Key | CP/M gets |
|---|---|
| Up, Down, Left, Right | `^E`, `^X`, `^S`, `^D` |
| Insert, Del | `^V`, `^G` |
| Home, End | `^Q S`, `^Q D` (start and end of the line) |
| Ctrl+Left, Ctrl+Right | `^A`, `^F` (word left and right) |
| Ctrl+Home, Ctrl+End | `^Q R`, `^Q C` (start and end of the file) |

This is always on. Ctrl+End includes a `^C`, so outside an editor it breaks the
running program as Ctrl-C does. PgUp, PgDn, the function keys and other sequences pass through
unchanged (PgDn's WordStar key is `^C`, CP/M's break key). Esc alone reaches CP/M after
a 50 ms wait for the rest of a sequence. The CP/M prompt and MBASIC have no cursor
movement or history, so the arrows do nothing useful there.

### Backspace

Backspace sends DEL (0x7F) from the terminal; `cpm` hands it to CP/M as ^H (0x08), the
code CP/M programs (MBASIC, the command processor, `ED`, WordStar) erase with. Without
that, MBASIC echoed the deleted character instead of erasing it.

### Speed

Flat out, the emulator is about as fast as a 30 MHz Z80: a 30000-iteration `FOR` loop in
MBASIC takes about 3 seconds. Games written for the machines of the time run far too fast.

`-m MHZ` limits it: `cpm -m 4` runs like a 4 MHz Z80. The speed is approximate (the emulator
counts instructions, not clock cycles) and moves in steps of 20 ms, running a batch of
instructions and then sleeping. Waiting for a key is not affected. A CP/M program that sets
the speed itself (RunCPM's BDOS call 254) overrides `-m`.

### Internal command processor

The command processor is RunCPM's internal CCP: `DIR`, `ERA`, `REN`, `TYPE`, `SAVE`,
`USER` and the other built-in commands work as in CP/M 2.2; `A:` to `P:` change the drive. Looking for a program on A: to D: is
added to it (see Drives).

## License

RunCPM is MIT-licensed, copyright Marcelo Dantas (`programs/sh/cpm/runcpm/LICENSE`).
Where each program on A: to D: comes from, and its license, is in
`programs/sh/cpm/disk/SOURCES.md` in the repository.
