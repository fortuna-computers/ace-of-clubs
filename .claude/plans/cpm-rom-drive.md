# Plan: drive A: in the ROM disk, Start menu (14.26c)

## Goal

The files of `programs/sh/cpm/disk/A/` (14.26a) go into `/sys/cpm/A/`, compressed;
`cpm` uses them as its read-only drive A:; the Start menu gets `[Emulators]` with CP/M.

## Before starting

Needs 14.26a (Andre OK'd its 0.69 MB deflated, 2026-12-19; if the ROM disk has no room,
stop and report, don't drop files), 14.26b and 16.61 (compressed files
on the ROM disk). If 16.61 is not done, add the files plain and say so in the commit.

## Decisions

modules/apps/cpm.md "CP/M emulator (14.26)"; Start menu: gui.md "Start menu
`[Emulators]`".

## Steps

1. `kernel/main/rom.cmake`: a loop over `programs/sh/cpm/disk/A/**` calling
   `rom_add("cpm/A/${relative}" "${path}" COMPRESS)` (16.61's macro, ~line 323), like
   the doc loop (~line 385). Skip `SOURCES.md` (it stays in the repo only).
2. `cpm`: default A: folder `/sys/cpm/A`; remove 14.26b's test override unless the
   test still needs it (if kept, document it in `cpm.md`).
3. Note the ROM summary before and after in the commit message (bytes added, plain and
   stored).
4. `programs/etc/start.menu`: new section `[Emulators]` right after `[Games]`, entry
   `CP/M = /sys/wm/term /sys/sh/cpm`.
5. Docs: `doc/user/apps/shell/cpm.md` gains the list of apps on A: with one line each
   (how to start it, e.g. `ZORK1`, `WS`) and the "save to B:" advice; any page listing
   the folders of `/sys` gains `/sys/cpm` (grep `doc/` for `/sys/games`).
6. `.claude/COVERAGE.md`: `cpm.t` entries; hand checks: Zork played a bit, a file edited
   in WordStar and saved on B:, a Turbo Pascal compile, all in `term`; the no-SD start;
   the Start menu entry.

## Tests (`test/board/cpm.t`, extend)

- With no override, `DIR A:` lists files from `/sys/cpm/A` (e.g. `ZORK1.COM`, `WS.COM`).
- `ls /sys/cpm/A/0` on the sh side lists the same; `cat` of a compressed file has the
  plain size (`wc -c` equals the size in `SOURCES.md` or a known one).
- Zork: `ZORK1` prints its opening text (`West of House`); `QUIT`, `Y` returns to `A>`.
- Write to A: gives the R/O error (the 14.26b check now against the ROM drive).
- MBASIC from A: saves to B:.

## Open

None.
