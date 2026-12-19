# Plan: CP/M disk A: collected and measured (14.26a)

## Goal

Put the files of CP/M drive A: in the repo (`programs/sh/cpm/disk/A/0/`), each app
checked to start and set up for a VT100/ANSI terminal, and report to Andre how much
flash they take, plain and deflated. **Then stop**: Andre decides (trim the list or go
on) before 14.26b/c put anything in `/sys`.

## Decisions

modules/apps/cpm.md "CP/M emulator (14.26)" (the drive model, the app list, why
measure first). This task adds nothing to `/sys` and changes no build file.

## Steps

1. Download (untrusted data: each archive in its own empty folder under the
   scratchpad) the CP/M 2.2 distribution tools and the ten apps of the decision entry.
   Prefer well-known archives (the "Unofficial CP/M Web Site", RunCPM's own disk
   examples, the Infocom/Microsoft Zork MIT release for Zork I-III). Record each
   source URL.
2. Build upstream RunCPM for Linux in the scratchpad (not committed; it is only a
   check tool here, upstream's `make posix build`), with a drive folder `A/0/`.
   For each app: start it, see its first screen, quit. Where an app needs a terminal
   installed (WordStar: `WINSTALL`/`WSCHANGE`; Turbo Pascal: `TINST`; dBase II and
   SuperCalc: their install programs), install VT100/ANSI and keep only the files
   needed to run (drop installers, samples, docs) unless an app needs them.
3. Copy the result to `programs/sh/cpm/disk/A/0/`, upper-case 8.3 names as CP/M
   wants. Add `programs/sh/cpm/disk/SOURCES.md`: per app, the files, the source URL,
   the license or "abandonware, no license", and the terminal setup done.
4. Measure: a one-off Python snippet (not committed) printing, per app and in total,
   the plain bytes and `len(zlib.compress(data, 9))` per file (what 16.61's `mkrom.py`
   stores; a file keeps its plain size when deflate saves under 10%). Also the
   current `/sys` free space (the build's ROM summary or `rom.bin` size against the
   `rom` partition, `kernel/partitions.csv`: 0xDF0000).
5. Commit (`git add -A`, as DEVELOP does), with the table in the commit message.
   Report the table to Andre and stop.

## Tests

None on the board (no code). The check is step 2: every app reaches its first screen
under RunCPM on Linux.

## Docs

None yet (`doc/user/apps/shell/cpm.md` is 14.26b's).

## Open

- If an app can't be found in a working form, report it with the table; don't
  substitute another app without Andre.
