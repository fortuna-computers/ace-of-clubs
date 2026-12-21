# Oddities

What is different in Ace of Clubs from other computers. When something goes
wrong, see [Troubleshooting](troubleshooting.md).

## The system

- **No users.** Everything is allowed to everyone; there are no owners or
  links, and `chown` succeeds and does nothing. Of the permission bits only two
  are kept: execute and write (`chmod +x`, `chmod a-w`). Writing to `/sys` fails
  (it is read-only).
- **FAT only.** The SD card is FAT: names are not case sensitive and there are
  no symbolic links. The execute bit is FAT's System attribute: a program copied
  from a PC (or already on the card from before) needs `chmod +x` once before it
  runs; `cp` keeps the bit. On Windows, `attrib +s file` sets it too.
- **A ROM disk.** `/sys` is part of the firmware. Changing it means rebuilding
  and flashing.
- **No `/home`, `/bin`, `/etc` at the root.** The root is virtual and lists
  only the volumes. Your home is `/sd/home`; your settings are in `/sd/etc`.
- **No signal handlers.** There are no `SIGINT` or `SIGWINCH`. Ctrl-C stops the
  foreground program and its pipeline outright; a program learns a new window
  size only when it asks.
- **One program, one process.** There is no `fork`: programs start others with
  `posix_spawn`. Each process has its own memory, freed when it ends.
- **Programs run from RAM.** A program is loaded into PSRAM when it starts.
- **Two terminals.** The serial terminal has two virtual terminals: the
  everyday one, and kshell's, shown one at a time.

## Limits

- **32 open files per process** (standard input, output and error count). A
  directory tree walk (`rm -r`, `du`) holds one per level, so it stops about
  29 levels down.
- **A command line is at most 16 KB**, and `sh` lines at most 510 bytes.
- **A temporary file** (`tmpfile()`) holds at most 1 MB.
- **Pipes** hold 4 KB; writes up to 512 bytes are atomic.
- **A program stops at once on a crash** (a CPU fault ends only that program):
  `sh` prints `Segmentation fault` for exit code 139.
- **Stopping a busy program** takes up to 2 seconds if it does no terminal or
  pipe input or output.

## The shell

- `#!` scripts need the interpreter's full path (`#!/sys/sh/lua`): there is no `/usr/bin/env`, and a script cannot be another script's interpreter.
- `sh` has no `&&`, `||`, `if`, `while`, `for`, functions or globbing (`*`): see [sh](apps/shell/sh.md#oddities).
- `vi`'s arrow keys act as `k j l h`; `:!` and filters are not supported.

## The serial link

- Bytes typed on the **serial terminal** can arrive garbled, mostly when Wi-Fi
  is on. It is a known hardware issue of the shared line; type slowly, or use
  the keyboard on the graphics card.
- `i2c scan` may show phantom devices at addresses 0x32 and 0x34 for the same
  reason.
- **kshell does not restore the desktop**: a program that was drawing finds
  the graphics card in terminal mode afterwards.
