# Plan: CP/M drives by kind, new software, ZCPR3, Backspace (18.8.1, 18.8.2a, 18.8.2b, 18.8.3)

Four tasks, each its own commit. Delete this file with the last.

Decision: `modules/apps/cpm.md` "Drives by kind and new software (18.8)".

## Facts (checked)

- `programs/sh/cpm/cpm.c:16-17`: `ROM_DRIVE_A "/sys/cpm/A"`, `SD_DRIVE_B "/sd/cpm/B"`;
  `cpm_drive_root[]` (`:19`) maps a drive to a host folder, `cpm_ro_drives` (`:20`) is the
  read-only bitmask (not RunCPM's `roVector`: `modules/apps/cpm.md` Decisions); `make_drive_b`
  (`:27-37`) creates B: on first run; `main` (`:39-58`) fills A: and B:.
- Drive A:'s files: `programs/sh/cpm/disk/A/0/` packed as `/sys/cpm/A/` by
  `kernel/main/rom.cmake:508-515` (compressed, `COMPRESS`).
- Command search (CP/M 2.2 build, `-DCCP_INTERNAL`, `rom.cmake:60`): `_ccp_search`
  (`programs/sh/cpm/runcpm/ccp.h:1237-1285`) tries the default drive, then only A: user 0
  (the CPM3 search chain at `:1241-1259` is not compiled).
- Console input: `_getch` (`programs/sh/cpm/abstraction_ace.h:630-640`) passes bytes as they
  come from the terminal; `term` sends 0x7F (DEL) for Backspace (check `ui_term_keys.c`).
- Users' docs: `doc/user/apps/shell/cpm.md` (Drives, Programs on A:).

## 18.8.1 Drives by kind

1. Move the files: `programs/sh/cpm/disk/A/0/` keeps the CP/M tools and `EXIT.COM`;
   new `disk/B/0/` languages (MBASIC, TURBO + .MSG/.OVR, Hi-Tech C and its stages, headers,
   libraries, M80, L80), `disk/C/0/` applications (WS*, DBASE*, SC2*), `disk/D/0/` games
   (ZORK*, HITCH*, ADVENTUR*). `rom.cmake` packs `disk/<X>/**` as `/sys/cpm/<X>/**`
   (generalize the A-only glob).
2. `cpm.c`: A:-D: from `/sys/cpm/A..D` (read-only bits 0-3); E: `/sd/cpm/E` created on first
   run (with `0/`), and on first run, if `/sd/cpm/B` exists and `/sd/cpm/E` does not, rename
   it and print `cpm: moved /sd/cpm/B to /sd/cpm/E (drive E:)`; F:-P: each `/sd/cpm/<X>` folder
   that exists, writable. No SD card: A:-D: only, the message names E:. Start on E: (A: when
   there is no SD card): find how RunCPM sets the start drive (grep `currentDrive` in
   `runcpm/main.c`/`cpm.h`) and set it from our layer, not by patching upstream if avoidable.
3. Command search: patch `_ccp_search` so the fallback after the default drive tries A:, B:,
   C:, D: (user 0), in that order. A patch to vendored code: keep it minimal, mark it
   `// ace:` and list it in `runcpm/README.ace`.
4. Overlays and data files: programs open their own files (`WS.OVR`, `TURBO.OVR`,
   `SC2.OVL`, `DBASEOVR.COM`, Zork's `.DAT`, Hi-Tech C's stages and headers) on the default
   drive, which is now E:. Our layer's file open (`_hostpath` / the BDOS open path in
   `abstraction_ace.h`): when a read-only open (F_OPEN, not make) on the default drive does
   not find the file, retry on the drive the running program was loaded from (remember it in
   `_ccp_search`'s result). Record this as provisional in `.claude/OPEN_QUESTIONS.md`
   ("CP/M: files found on the program's drive") with where it lives. Then check each program
   on the board: WS edits and saves a file on E:, TURBO compiles and runs a program, SC2 loads,
   DBASE starts, `C -V HELLO.C` compiles on E:, MBASIC saves, ZORK1 starts and saves.
   If one still fails, find the program's own drive setting (WordStar's install, Hi-Tech C's
   `-I`) before adding more fallbacks.
5. Tests: `test/board/test_cpm.py` (and its fixtures: grep the drive letters it uses) updated:
   DIR on each drive, `SAVE` on E:, a write on A:-D: gives R/O, a folder `/sd/cpm/F` shows as F:,
   the B-to-E rename. A host test for the drive table function if it is pure.
6. Docs: `doc/user/apps/shell/cpm.md` (Drives table, Programs by drive, the rename),
   `modules/apps/cpm.md` Code map.

## 18.8.2a Add the new software

Andre (2026-12-20): add them regardless of license (abandonware). Sources found in planning
(check each still downloads; `.lbr`/`.ark` archives need unpacking on the PC: `lbrate` or a
short Python script, no new tool in the build):

| Title | Where | Notes |
|---|---|---|
| Ladder (Yahoo Software 1982) | `ladder13.lbr`, classiccmp.org Walnut Creek mirror `cpmarchives/cpm/Software/WalnutCD/lambda/soundpot/f/ladder13.lbr` (linked from github.com/mecparts/Ladder's README); VT100 Turbo Pascal rewrite with a compiled `LADDER.COM`: git.imzadi.de/acn/vt100-games (`LadderTP`) | Prefer the VT100 build: the original needs a terminal install (its config program) |
| Catchum (Yahoo Software 1982) | git.imzadi.de/acn/vt100-games (`CatChum`, `CATCHUM.DAT` already set for VT100) | Same Kaypro disk as Ladder |
| Sargon Chess | github.com/z80playground/sargon-cpm (CP/M build for VT100); Udo Munk's z80pack chess disk image (`SARGON.COM`, `SARGON2.COM`) | Take the z80playground build |
| VDE 2.66 (Eric Meyer) / ZDE | `vde266.lbr`, Walnut Creek CP/M CD (`lambda/soundpot/p/`), mirrored on discmaster.textfiles.com; the manual says free for all to use | Install for VT100 with its own installer (`VINST`) on the PC under RunCPM, keep the configured `.COM`; ZDE (Carson Wilson's successor) only if VDE fails |
| NSWEEP 2.07 | `nswp207.lbr` / `nswp207.arc`: oak.oakland.edu CP/M mirror, mirrors.nic.funet.fi/pub/cpm, Walnut Creek CD (`NSWP207.COM`, `NSWEEP.DOC`) | |
| F83 Forth (Laxen & Perry, public domain) | `f83v210.lbr`, Walnut Creek CD `beehive/cpmforth/`; `f83v2-80.ark` mirrored at github.com/pvmm/msx-forth83 (README has its MD5) | Needs its `.BLK` source/screens files too |
| ZCPR3 | not a program: RunCPM's own CCP binaries `CCP-ZCP3.60K` (the RunCPM repository's `CCP/` folder; name from `runcpm/globals.h:92`) | See 18.8.2b |

Steps:
1. Download, unpack, and place: games (Ladder, Catchum, Sargon) on D:, VDE on C:, F83 on B:,
   NSWEEP on A:. Configure for the VT100 terminal where needed; keep only the files that run
   (and their docs if small).
2. Credits and sources in `programs/sh/cpm/disk/SOURCES.md` (not packed: check the rom
   glob only takes `disk/<X>/`).
3. Board test: each new program starts (`test_cpm.py`, one line each: run it, see its title
   text, leave).
4. Docs: `doc/user/apps/shell/cpm.md` program table with the new rows and their credits.

## 18.8.2b ZCPR3 (smoke, then stop and report)

1. Build a test `cpm` with `-DCCP_ZCPR3` instead of `-DCCP_INTERNAL` (`rom.cmake:60`) and put
   `CCP-ZCP3.60K` (the TPA size RunCPM uses: check `TPASIZE`) on A:. Not committed yet.
2. Check: it boots, runs a program from each drive (ZCPR3 has its own command search path:
   set it to A:-D: instead of the 18.8.1 patch, which only serves the internal CCP), `EXIT`
   and Ctrl-] still leave, SUBMIT works.
3. **Stop** and report to Andre: works or not, what is lost or gained against the internal
   CCP. He decides whether `cpm` switches to ZCPR3 (then a follow-up commit does it, with the
   docs) or keeps the internal one.

## 18.8.3 Backspace in MBASIC (and other programs)

1. Reproduce: in `term`, MBASIC, type `PRINT 1X`, Backspace, `2`, Enter. Log the bytes `_getch`
   returns (a temporary `fprintf(stderr, ...)`).
2. Expected cause: term sends 0x7F; MBASIC 5.21 treats 0x7F as CP/M "rubout" (echoes the
   deleted character) and only ^H (0x08) erases on screen. The CCP and ED behave the same.
3. Fix in our layer: map 0x7F to 0x08 in `_getch`/`_kbhit`'s pending byte. Check what the
   other programs do with ^H before committing: WordStar (^H is its own key: check it still
   deletes left), Turbo Pascal's editor (WordStar keys), SC2, VDE, the CCP, ED. If a program
   needs 0x7F, add a setting `cpm.backspace` (`bs` default, `del`) and document it.
4. Test: a board test in `test_cpm.py`: MBASIC, `PRINT 1X`, Backspace, `2`, Enter prints 12.
5. Docs: `doc/user/apps/shell/cpm.md` (keys).
