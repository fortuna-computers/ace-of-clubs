# Plan: XM loads slowly and plays choppily (18.4.1)

## Goal

Make XM files load fast and play without dropouts, or show that they can't and leave XM's
removal to a follow-up task. Decision: `modules/apps/player.md` "XM speed (18.4.1)":
keep XM if a typical 8-channel XM loads in under 2 s and plays with no missed audio block.

## Facts (checked)

- `sdk/xm/xmfile.c:13`: `SCAN_RATE 1000`; the length comes from playing the whole song
  silently at 1000 Hz (`:33-51`, up to an hour of song), and seeking does the same
  (`:164-168`). `XM_PRESCAN_DATA_SIZE` / `xm_prescan_module` are used before loading (`:60-65`).
- `sdk/xm/xm_config.h:11-12`: `XM_LINEAR_INTERPOLATION 1`, `XM_RAMPING 1`;
  `:31-33`: `exp2f`, `log2f`, `sqrtf` are shims through double `exp`/`log`/`sqrt` (the
  ABI has no float math: OPEN_QUESTIONS "XM (16.39)"). The ESP32-S3's FPU does single
  precision only; double is software.
- Output: int16 stereo at 44100 Hz (`XMF_RATE`), generated `BLOCK` = 256 frames at a time
  (`:16`, `:152`).
- Board smoke program: `programs/tests/xmsmoke/xmsmoke.c` (built with `${ACE_XM}`,
  `kernel/main/rom.cmake:56`). Host test `sdk/xm/test/` with `make_xm.py` fixtures.
- Front ends: `play`, `player`, `game_music_file` (through `<audiofile.h>`, `AF_XM`).

## Steps

1. **Measure** (extend `xmsmoke`): with Andre's file `/sd/home/sounds/devil_of_the_desert.xm` (the one that loads
   slowly and stutters; the test fixtures are too small to tell) print: open time split into
   prescan, load, length scan; then the average and worst µs per `BLOCK` over 30 s of
   generation, against the block's real-time budget (256 / 44100 s = 5.8 ms). Run it, and
   record the numbers in the commit message.
2. **Cheap fixes, one at a time, measuring after each** (stop when the targets are met):
   a. Length: drop the silent full-song scan from open. Options, in order: libxm's own
      length/loop detection if `src/` has one (grep `xm_get_position`, `loop_count`); else
      scan lazily the first time `xmf_length` is asked (`play` shows it, `player` shows it:
      then show `--:--` until known, if the front end allows) or at `SCAN_RATE` 250.
      Seek keeps working (it may get slower: acceptable).
   b. Math: the shims to float. `expf`/`logf`/`sqrtf` are not in the ABI either; write
      single-precision versions in `sdk/xm/compat/` (sqrtf: the FPU instruction via
      `__builtin_sqrtf`; exp2f/log2f: a short polynomial is fine for pitch at 12 microstep
      bits). Check where libxm calls them: if only at note start (period to frequency), this
      won't matter: measure before writing it.
   c. `XM_RAMPING 0`, then `XM_LINEAR_INTERPOLATION 0`: listen for clicks (hand check).
   d. Mixing at 22050 Hz and doubling each frame to 44100 on output.
   e. Compiler flags: `-O2` for the libxm sources if they build at `-Os` (check `ACE_XM`'s flags).
3. **Decide**: targets met: keep the fixes, update the docs. Not met: stop, write the numbers
   in `.claude/OPEN_QUESTIONS.md` "XM (16.39)" and report to Andre; the removal is a new task
   (`TASKS.md` 18.4.2) he approves.

## Tests

- Host: `sdk/xm/test/` still passes; if the length changes method, a test that the length of
  each fixture matches the old scan within 1 s.
- Board: `xmsmoke` prints `ok`; the XM lines of the audio `.t` files still pass.
- Hand check (COVERAGE): the reference XM in `player` starts in under 2 s and plays 1 minute
  with no stutter; same with Wi-Fi on.

## Docs

`doc/developer/xm.md` (length is now lazy / the quality options), `doc/user/apps/gui/` player
page if it gives XM limits. `modules/apps/player.md` Code map if files are added in `compat/`.
