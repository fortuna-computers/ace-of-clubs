# cpm

Runs CP/M 2.2 in the terminal, on the RunCPM emulator (a Z80 and CP/M's BDOS written in C).

## Synopsis

```
cpm
```

## Description

`cpm` takes no arguments (anything else prints `usage: cpm` and exits with 2). It
starts the emulator in the current terminal and shows CP/M's command prompt, `A0>`
(drive A:, user 0). The terminal is in raw mode while it runs: every key, Ctrl-C and
Ctrl-S included, goes to CP/M, and VT100/ANSI sequences pass through to the
[terminal window](../gui/term.md) or the UART. CP/M programs written for a VT100 or
ANSI terminal work as they are.

### Drives

| Drive | Where it is | Writable |
|---|---|---|
| A: | `/sys/cpm/A` (the ROM disk) | no |
| B: | `/sd/cpm/B` on the SD card, created on the first run | yes |

CP/M's drive A: and user 0 are the folder `A/0/` of the host folder, so B:'s files are
`/sd/cpm/B/0/NAME.EXT` (names in capitals). Use `B:` at the prompt to change drive, or
a prefix, as in `SAVE "B:T.BAS"`. The other drives (C: to P:) do not exist; selecting
one prints CP/M's `Bdos Err on C: Select`.

Writing to A: (saving, creating, deleting, renaming) gives CP/M's own error,
`Bdos Err on A: R/O`; press a key and CP/M restarts at `A0>`. Nothing is lost. Without an
SD card `cpm` starts with A: only and says `cpm: no SD card, drive B: unavailable`.

Drive A: is read-only, so save your work to B: (`SAVE "B:T.BAS"`, `B:` then the
program's own save command, or `PIP B:=A:NAME.EXT`).

### Programs on A:

| Start with | What it is |
|---|---|
| `ZORK1`, `ZORK2`, `ZORK3`, `HITCH` | Infocom's Zork I-III and The Hitchhiker's Guide to the Galaxy |
| `ADVENTUR` | Colossal Cave Adventure |
| `WS` | WordStar 4 (word processor) |
| `MBASIC` | Microsoft BASIC-80 5.21 (`SYSTEM` leaves it) |
| `TURBO` | Turbo Pascal 3.01A |
| `C` | Hi-Tech C 3.09 (compiler; `CPP`, `P1`, `ZAS`, `LINQ` are its stages) |
| `M80`, `L80` | Microsoft macro assembler and linker |
| `DBASE` | dBase II 2.41 |
| `SC2` | SuperCalc 2 (spreadsheet) |
| `PIP`, `STAT`, `ED`, `ASM`, `LOAD`, `DDT`, `DUMP`, `SUBMIT`, `XSUB` | CP/M 2.2's own tools |

`DIR` shows the rest. From the shell, `ls /sys/cpm/A/0` lists the same files. The
terminal window is the best place to run it: `Start` > `Emulators` > `CP/M` opens
`cpm` in one.

### Leaving

Type `EXIT` at the prompt (RunCPM's `EXIT.COM` on A:) to return to the shell. Ctrl-]
leaves at once, whatever CP/M is doing. Ctrl-C is CP/M's (it breaks a BASIC program or
restarts the command processor), so it does not stop `cpm`.

### Backspace

Backspace sends DEL (0x7F) from the terminal; `cpm` hands it to CP/M as ^H (0x08), the
code CP/M programs (MBASIC, the command processor, `ED`, WordStar) erase with. Without
that, MBASIC echoed the deleted character instead of erasing it.

### Speed

The emulator runs a 30000-iteration `FOR` loop in MBASIC in about 3 seconds, about as
fast as a 4 MHz Z80.

### Internal command processor

The command processor is RunCPM's internal CCP: `DIR`, `ERA`, `REN`, `TYPE`, `SAVE`,
`USER` and the other built-in commands work as in CP/M 2.2; `A:` to `P:` change the drive.

## License

RunCPM is MIT-licensed, copyright Marcelo Dantas (`programs/sh/cpm/runcpm/LICENSE`).
