# Plan: new CP/M software (18.8.2a)

18.8.1 and 18.8.3 are done; 18.8.2b (ZCPR3) is closed (`modules/apps/cpm.md` "Keep the
internal CCP (18.8.2b)"). Delete this file with 18.8.2a.

Decisions: `modules/apps/cpm.md` "Drives by kind and new software (18.8)" and "CP/M software
unpacking (18.8.2a)".

## Facts (checked)

- ROM drives: `programs/sh/cpm/disk/<X>/0/` is packed as `/sys/cpm/<X>/` by
  `kernel/main/rom.cmake:510` and on. A: tools and Hi-Tech C, B: languages, C: applications,
  D: games. E: (`/sd/cpm/E`) is the writable start drive.
- `programs/sh/cpm/disk/SOURCES.md`: one section per program (files, source, license);
  14.26a checked each app under upstream RunCPM on Linux.
- Board test: `test/board/test_cpm.py` (e.g. `test_zork_starts_and_quits`, `:191`, is the
  pattern for "starts and leaves").
- User doc: `doc/user/apps/shell/cpm.md`, section "Programs".
- The 2026-12-20 queue run (`.claude/queue-logs/31.stop`): every source below downloads;
  Ladder's original archive, NSWEEP 2.07 and F83 2.1.0 are crunched (`.CZM` members in
  `.lbr`); the queue's permission check refused running `UNCR80.COM` in an emulator and
  installing packages. `nomarch` (for `.arc`/`.ark`) is now installed on the PC.

## Sources

| Title | Where | Drive | Notes |
|---|---|---|---|
| Ladder (Yahoo Software 1982) | VT100 Turbo Pascal rewrite with a compiled `LADDER.COM`: git.imzadi.de/acn/vt100-games (`LadderTP`) | D: | No unpacking |
| Catchum (Yahoo Software 1982) | git.imzadi.de/acn/vt100-games (`CatChum`, `CATCHUM.DAT` already set for VT100) | D: | No unpacking |
| Sargon Chess | github.com/z80playground/sargon-cpm (CP/M build for VT100) | D: | No unpacking |
| VDE 2.66 (Eric Meyer) | `vde266.lbr`, Walnut Creek CP/M CD (`lambda/soundpot/p/`), mirrored on discmaster.textfiles.com; plain `VDE266.COM` and `VINST266.COM` also exist | C: | Configure for VT100 with `VINST` (step 3); ZDE only if VDE fails |
| NSWEEP 2.07 | `nswp207.lbr` / `nswp207.arc`: oak.oakland.edu CP/M mirror, mirrors.nic.funet.fi/pub/cpm, Walnut Creek CD | A: | `NSWP207.COM`; its doc only if small |
| F83 Forth 2.1.0 (Laxen & Perry, public domain) | `f83v210.lbr`, Walnut Creek CD `beehive/cpmforth/`; `f83v2-80.ark` at github.com/pvmm/msx-forth83 (README has its MD5) | B: | Needs its `.BLK` files too |

Fallback only if an archive will not unpack: the older plain copies (NSWEEP 1983
`nswp.com`, SIG/M volume 204 `f83.com`); say so in the commit message.

## Steps

1. **Unpacker** (scratchpad only, not committed): a short Python script that lists an `.lbr`
   and extracts its members, decoding squeezed (`.?Q?`) and crunched (`.?Z?`, LZW v2,
   "CRUNCH 2.x") members. Downloads and their unpacking go in their own empty folder in the
   scratchpad; run Python with `-I`. `.arc`/`.ark`: `nomarch`. Check each unpacked `.COM`
   against any CRC the archive carries.
2. **Place the files** in `disk/<X>/0/` (table's Drive column), upper-case 8.3 names. Keep
   only what runs (and docs if small). Check none collides with a name on another drive
   (the command search tries A: to D: in order).
3. **VDE for VT100**, by hand on the board: copy `VDE266.COM` and `VINST266.COM` to
   `/sd/cpm/E/0/`, run `cpm`, `VINST266` on E:, pick VT100/ANSI (80x24), save as `VDE.COM`;
   copy `VDE.COM` back from the SD card (httpd or `ftp`) into `disk/C/0/`. Remove both from
   E: afterwards. If VINST cannot produce a working VT100 VDE, use ZDE the same way.
4. **Credits**: one section per program in `programs/sh/cpm/disk/SOURCES.md` (files, source
   URL, version, license: "abandonware" or "public domain" as in the file's other sections,
   any setup done).
5. **Board test** in `test_cpm.py`, one per program: run it from E:, see its title or first
   screen text, leave (its quit key, or Ctrl-C/Ctrl-] if it has none: check which leaves
   cleanly). F83: start, `2 3 + .` prints 5, `BYE`. NSWEEP: starts and lists E:, quits.
6. **Docs**: `doc/user/apps/shell/cpm.md` "Programs": the new rows (drive, what it is,
   how to leave), credits pointing to `SOURCES.md`. If 18.8.4 is done (`disk/A/0/README.TXT`
   exists), add the new programs to its drive lines too.
7. Build, flash, run the `cpm` board tests (`run.py` with `test_cpm.py`), and check the ROM
   image still fits (the build fails if not: report the size).

## Open

- Whether each program's keys work in `term` (Ladder and Catchum use arrow keys or WordStar
  keys): note what was seen in the commit message; a hand check line in `.claude/COVERAGE.md`
  for each game.
