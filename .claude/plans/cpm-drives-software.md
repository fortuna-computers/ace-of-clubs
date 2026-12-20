# Plan: CP/M drives by kind, new software, Backspace (18.8.1, 18.8.2a, 18.8.2b, 18.8.3)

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

## 18.8.2a Sources and licenses of the new software (stop and report)

1. For Ladder, Catchum, Sargon Chess, VDE (and ZDE), NSWEEP, F83 Forth and ZCPR3: find a
   download (period archives such as the Walnut Creek CP/M CD mirrors, the authors' pages),
   the exact file names and sizes, and what each says about redistribution.
2. ZCPR3 smoke: RunCPM builds with `-DCCP_ZCPR3` instead of `CCP_INTERNAL`
   (`runcpm/globals.h:51-57,91`) and loads the CCP binary from A:. Build a test `cpm` that
   way (not committed), check it boots and runs a program from each drive. It replaces the
   internal CCP for everyone, and the search-path patch of 18.8.1 is for the internal one.
3. **Stop**: write the table (title, file, source URL, license or status, size, works y/n)
   in the commit message of a doc-only commit or in the conversation, and ask Andre which to
   add and whether to switch to ZCPR3. Nothing is committed to `disk/` yet.

## 18.8.2b Add the approved software

1. Files into the drives of 18.8.1 (games D:, VDE/ZDE C:, F83 B:, NSWEEP A:). Configure
   what needs it for a VT100 terminal (Ladder's and VDE's terminal install; keep the
   configured binaries).
2. ZCPR3 if approved: per 18.8.2a's findings (it may be its own task if it is big).
3. Board test: each new program starts (`test_cpm.py`, one line each: run it, see its title
   text, leave).
4. Docs: `doc/user/apps/shell/cpm.md` program table with the new rows and their credits.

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
