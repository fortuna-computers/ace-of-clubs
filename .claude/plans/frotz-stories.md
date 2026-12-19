# Plan: Z-code story files collected, with licenses (14.28a)

## Goal

Put the story files that `/sys/zcode/` will ship in the repo (`programs/zcode/`), each
with its source and license, and have the ROM disk pack them. **Then report** (sizes
and licenses) and go on: Andre approved in advance (frotz.md "Frotz (14.28)").

## Decisions

modules/apps/frotz.md "Frotz (14.28)" (about five games in the ROM). Exact choices:
- Repo folder `programs/zcode/`, served as `/sys/zcode/`. Names lower case, no spaces,
  at most `rom_name_max` (31) characters (`kernel/main/rom.cmake:16`), with the story's
  own extension (`.z3`, `.z5`, `.z8`; no `.zblorb` unless the game only exists as one).
- No v6 stories (not supported).

## Steps

1. Download (untrusted data: each file in its own empty folder under the scratchpad;
   record every URL). Candidates, in order of preference; take five, at most ~1 MB in
   all (plain):
   - **Zork I** (Infocom; Microsoft released Zork I-III under the MIT license in
     November 2025, github.com/historicalsource/zork1). Check that the release has the
     compiled story (`COMPILED/zork1.z3` or similar) and that the MIT license covers it;
     if the story file is not in the release, skip Zork and say so.
   - **Adventure** (Graham Nelson's Inform port of Colossal Cave, `Advent.z5`, IF Archive
     `games/zcode/`).
   - **Lost Pig** (Admiral Jota, 2007), **Bronze** (Emily Short), **9:05** (Adam
     Cadre), **Photopia** (Adam Cadre), **Curses** (Graham Nelson), **Spider and Web**
     (Andrew Plotkin): IF Archive `games/zcode/`. Keep only those whose terms allow
     redistribution (freeware notice in the archive's entry, the game's own text or
     the author's site); say what each one says.
   - Also fetch **czech.z5** (the Z-machine compliance test, IF Archive
     `infocom/interpreters/tools/`) into `test/board/zcode/` (not `/sys`): 14.28b uses it.
2. Copy the picks into `programs/zcode/`. Add `programs/zcode/SOURCES.md` (it ships,
   readable in mdview): per story, title, author, year, Z-machine version, release and
   serial (Frotz shows them; else from the archive entry), source URL, license or the
   quoted redistribution terms, size.
3. `kernel/main/rom.cmake:353`: add `zcode` to `rom_subdirs`. Build; check the ROM
   manifest (or `ls /sys/zcode` on the board) lists every file.
4. Commit (`git add -A`).
5. Report in `.claude/QUEUE_REPORT.md` (or to Andre when interactive) and finish the
   task, don't wait: the table of step 2, the total bytes, plain and deflated
   (`gzip -9 -c | wc -c` per file on the PC), and any candidate dropped and why.

## Tests

None beyond the build and the listing (no code yet).

## Docs

None (`SOURCES.md` is data). Pages come with 14.28b and e.

## Open

None.
