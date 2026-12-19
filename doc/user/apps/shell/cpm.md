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

The environment variable `CPM_A` names another folder for drive A:. The board's test
uses it; it is still read-only.

### Leaving

Type `EXIT` at the prompt (RunCPM's `EXIT.COM` on A:) to return to the shell. Ctrl-]
leaves at once, whatever CP/M is doing. Ctrl-C is CP/M's (it breaks a BASIC program or
restarts the command processor), so it does not stop `cpm`.

### Speed

The emulator runs a 30000-iteration `FOR` loop in MBASIC in about 3 seconds, about as
fast as a 4 MHz Z80.

### Internal command processor

The command processor is RunCPM's internal CCP: `DIR`, `ERA`, `REN`, `TYPE`, `SAVE`,
`USER` and the other built-in commands work as in CP/M 2.2; `A:` to `P:` change the drive.

## License

RunCPM is MIT-licensed, copyright Marcelo Dantas (`programs/sh/cpm/runcpm/LICENSE`).
