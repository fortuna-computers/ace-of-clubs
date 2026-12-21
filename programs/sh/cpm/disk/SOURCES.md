# CP/M drives A: to D: sources

The files of the CP/M ROM drives (`A/0/` to `D/0/`, user 0), collected for 14.26a and
split by kind in 18.8.1: A: CP/M's tools and Hi-Tech C (its driver looks for its stages
on A:) and NSWEEP, B: MBASIC, Turbo Pascal, M80, L80, F83 Forth, C: WordStar, dBase II,
SuperCalc 2, D: the games.
The sections below are by program. Each
app was checked to reach its first screen (and the tools and compilers to build
and run a small program) under upstream RunCPM 6.9 (commit 3c11bdb, `make posix
build`) on Linux, in an 80x24 xterm-like terminal; 18.8.2a's programs (NSWEEP, F83,
Ladder, CatChum, Sargon) were checked under our own `cpm` on the board instead
(`test/board/test_cpm.py`). Apps that need a terminal
installed are set up for VT100/ANSI; their installers, samples and docs are not
kept. Sizes: `git log` of 14.26a.

Licenses: "abandonware" means the owner never released it; Andre accepted the
takedown risk (modules/apps/cpm.md "CP/M emulator (14.26)"). Keeping all of A:
in this one folder makes removing an app easy.

## CP/M 2.2 tools

- Files: `PIP.COM`, `STAT.COM`, `ED.COM`, `ASM.COM`, `LOAD.COM`, `DDT.COM`,
  `DUMP.COM`, `SUBMIT.COM` (with Digital Research's patch: `$$$.SUB` goes to A:),
  `XSUB.COM`, and RunCPM's `EXIT.COM` (leaves the emulator).
- Source: RunCPM's `DISK/A0.zip`, https://github.com/MockbaTheBorg/RunCPM
  (`EXIT.COM` is RunCPM's own, MIT).
- License: Digital Research CP/M 2.2, free to use and redistribute (Lineo's 2001
  permission, http://www.cpm.z80.de/license.html).
- Setup: none.

## Zork I, II, III

- Files: `ZORK1.COM`/`ZORK1.DAT`, `ZORK2.COM`/`ZORK2.DAT`, `ZORK3.COM`/`ZORK3.DAT`
  (Zork I release 88, Zork II 48, Zork III 17).
- Source: http://www.retroarchive.org/cpm/games/zork123_80.zip
- License: the games are MIT since Microsoft released Zork I-III's sources in 2025
  (https://github.com/historicalsource/zork1, zork2, zork3); the `.COM` files are
  Infocom's CP/M interpreter (version C, 2.5.85): abandonware.
- Setup: none (the interpreter needs no terminal codes).

## The Hitchhiker's Guide to the Galaxy

- Files: `HITCH.COM`, `HITCH.DAT` (release 60, serial 861002).
- Source: the story file `gamefiles/hitchhiker-r60-s861002.z3` of
  https://archive.org/details/infocom-games-source, saved as `HITCH.DAT`.
  `HITCH.COM` is `ZORK1.COM` with the data file name at offset 5 changed from
  `ZORK1   ` to `HITCH   ` (the interpreter opens `<name>.DAT`).
- License: abandonware (Infocom, Douglas Adams).
- Setup: none.

## WordStar 4

- Files: `WS.COM`, `WS.OVR`, `WSMSGS.OVR`, `WSHELP.OVR`, `WSSHORT.OVR`,
  `WSPRINT.OVR` (the 16 KB one from `program/`).
- Source: http://www.retroarchive.org/cpm/text/WS400DSK.zip (`program/`).
- License: abandonware (MicroPro).
- Setup: `WINSTALL` (from `install/`): console "ANSI Standard (DEC VT-100)",
  printer left at "Draft Printer". Left out: the spelling dictionary
  `MAINDICT.CMP` (163 KB; "S check spelling" will not work), `WSINDEX.XCL`, the
  printer drivers, samples and the installers.

## MBASIC 5.21

- Files: `MBASIC.COM` (BASIC-80 Rev. 5.21, 28-Jul-81).
- Source: http://www.retroarchive.org/cpm/lang/Mbasic.com (RunCPM's disk has 5.29
  instead).
- License: abandonware (Microsoft).
- Setup: none.

## Turbo Pascal 3.01A

- Files: `TURBO.COM`, `TURBO.MSG` (compiler error messages), `TURBO.OVR`.
- Source: http://www.retroarchive.org/cpm/lang/TP_301A.ZIP
- License: abandonware (Borland).
- Setup: `TINST`, screen "ANSI", 3 MHz for delays. Left out: `TINST.*`, the
  MicroCalc sample.

## dBase II 2.41

- Files: `DBASE.COM`, `DBASEOVR.COM`, `DBASEMSG.TXT` (help text).
- Source: http://www.retroarchive.org/cpm/dbase/ashtonpak.zip,
  `DBASE-II/CPM80/V2-41/D1/`. (`dbaseii.zip`, 2.43, has no `INSTALL.COM` and comes
  set up for an ADM-3A/Kaypro-style terminal.)
- License: abandonware (Ashton-Tate).
- Setup: `INSTALL` (3.5B): full screen, terminal "VT-100", no other changes.

## SuperCalc 2

- Files: `SC2.COM`, `SC2.OVL`, `SC2.HLP`.
- Source: http://www.retroarchive.org/cpm/business/sc2.zip
- License: abandonware (Sorcim).
- Setup: none: it came installed for "DEC VT-100" (checked in its `INSTALL`).
  Left out: `INSTALL.*`, `SDI.*`, `MAINTAIN.COM`, `DATTIM.COM`, the sample sheets.

## M80/L80

- Files: `M80.COM`, `L80.COM` (Link-80 3.44).
- Source: http://www.retroarchive.org/cpm/lang/m80.com and `l80.com`.
- License: abandonware (Microsoft).
- Setup: none.

## Hi-Tech C 3.09-22

- Files: `C.COM` (the front end `dist/C309-22.COM`), `CPP.COM`, `P1.COM`,
  `CGEN.COM`, `OPTIM.COM`, `ZAS.COM`, `LINQ.COM`, `$EXEC.COM`, `CRTCPM.OBJ`,
  `LIBC.LIB`, `LIBF.LIB` (floats, `-LF`), and the headers (`*.H`).
- Source: https://github.com/agn453/HI-TECH-Z80-C (commit 54071b5), `dist/`.
- License: HI-TECH Software's: free for any use, private or commercial, as is.
- Setup: none. The front end runs `0:A:$EXEC.COM`. Upstream RunCPM takes any file
  on A: whose name starts with `$` for a pending `$$$.SUB` and deletes it at start
  (`_CheckSUB`, `$???????.???`), so `C` fails with "Can't execute 0:A:$EXEC" after a
  restart: 14.26b must handle it (A: read-only, or a fix in the drive layer).

## Colossal Cave Adventure

- Files: `ADVENTUR.COM`, `ADVENTUR.MSG`, `ATAB.DAT`, `COMMON.DAT`, `KTAB.DAT`,
  `LTEXT.DAT`, `RTEXT.DAT`, `STEXT.DAT`, `TRAVEL.DAT`.
- Source: http://www.retroarchive.org/cpm/games/manygame.zip, `ADVENT~2/`.
  `ADVENTUR.MSG` was unsqueezed from `ADVENTUR.MQG` with USQ 1.20 under RunCPM.
- License: none known; its doc says it "was received without any conditions
  regarding distribution and no copyright notice".
- Setup: none. It starts with "Type 3 digits, please." (the random seed).

## NSWEEP 2.07

- Files: `NSWEEP.COM` (A:).
- Source: `nswp207.arc`, https://mirrors.nic.funet.fi/pub/cpm/archivers/nswp207.arc
  (crunched members, unpacked with `nomarch`, CRCs checked).
- License: abandonware (Dave Rand, 1984).
- Setup: none. Left out: `NSWEEP.HLP` (needs a `HELP.COM`) and `S.DOC`.

## F83 Forth 2.1.0

- Files: `F83.COM` and the source and example blocks `KERNEL80.BLK`, `META80.BLK`,
  `CPU8080.BLK`, `EXTEND80.BLK`, `UTILITY.BLK`, `CLOCK.BLK`, `BASIC.BLK`,
  `HUFFMAN.BLK` (B:).
- Source: `f83v2-80.ark` of the Walnut Creek CP/M CD (`cpm/forth-83/`, via
  https://discmaster.textfiles.com/browse/7022/CPM_CDROM.iso/cpm/forth-83/f83v2-80.ark),
  MD5 8c5017e406add5aa0dcd9e99a2514bc2, unpacked with `nomarch`.
- License: public domain (Henry Laxen and Michael Perry).
- Setup: none. Left out: `EXPAND80.BLK` (it expands `.HUF` files the archive does not
  have) and the docs (`README.80` is WordStar text).

## Ladder

- Files: `LADDER.COM`, `LADDER.DAT` (D:; version 1.33TP).
- Source: `LadderTP/` of https://git.imzadi.de/acn/vt100-games (commit 12e2e2c), the
  Turbo Pascal rewrite of https://github.com/mecparts/Ladder, compiled for VT100.
- License: the rewrite is GPL-3.0; the game is Yahoo Software's (1982, abandonware),
  and the `.COM` carries Turbo Pascal 3's runtime (abandonware, Borland).
- Setup: none (keys 8/2/4/6, Space jumps; `E` on its menu leaves).

## CatChum

- Files: `CATCHUM.COM`, `CATCHUM.DAT` (D:).
- Source: `CatChum/` of https://git.imzadi.de/acn/vt100-games (commit 12e2e2c),
  `CATCHUM.DAT` already set for VT100.
- License: abandonware (Yahoo Software).
- Setup: none. Left out: `CATCONF.COM` (its VT100 setting is wrong, says the source).

## Sargon Chess

- Files: `SARGON.COM` (D:; the source's `sargon78.com`, renamed).
- Source: https://github.com/z80playground/sargon-cpm (commit e1cd5be), John Squires's
  2021 CP/M port of Sargon (1978) for VT100.
- License: abandonware (Dan and Kathe Spracklen); the port states none.
- Setup: none.

## A:README.TXT

- Files: `README.TXT`, written for the Ace of Clubs (CRLF, Ctrl-Z end, 64 columns):
  what each drive holds, where your files go and how to leave.
- Source: none; it is the Ace's own text, from `doc/user/apps/shell/cpm.md`.
- License: the same as the repository.
- Setup: none.
