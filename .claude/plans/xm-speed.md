# Plan: XM cheap fixes (18.4.1)

## Goal

Commit the cheap speed fixes the 2026-12-20 queue run measured (they live in the stash
`queue: 18.4.1 skipped`): XM files open about 5x faster and mix about 8% faster. Nothing
more: no lazy length, no 22 kHz mixing, no deeper buffer. Decision: `modules/apps/player.md`
"XM speed (18.4.1)" (updated 2026-12-20: XM stays, heavy files may still stutter).

## Facts (checked)

- The stash (find it with `git stash list | grep '18.4.1'`; its index moves) changes:
  - `sdk/xm/libxm_play.c`: new `xm_count_frames(ctx, max)`, ours, not upstream: steps the
    song tick by tick without mixing until it loops.
  - `sdk/xm/xmfile.c`: `measure()` uses `xm_count_frames` instead of
    `xm_generate_samples` one frame at a time; plus **temporary `TIMING` code** (the `T()`
    helper, `<stdio.h>`/`<time.h>` includes, `t0`/`t1` and the `fprintf` in `start()`):
    remove it all.
  - `sdk/xm/xm_config.h`: single-precision `xm_exp2f`/`xm_sqrtf` replace the double shims
    (`log2f` stays a double shim: it runs once per sample at load); and
    `XM_LINEAR_INTERPOLATION 0`: **revert that line to 1** (it saved only 2%, not worth
    the sound).
  - `kernel/main/rom.cmake`: `-O2` for the `audio` library (`lib_cflags_audio`) and for
    `xmsmoke` (`program_cflags_xmsmoke`, which compiles the libxm sources itself).
- A change to `xm_config.h` alone does not rebuild the libxm wrappers: touch `sdk/xm/*.c`
  (or do a clean build) before measuring.
- Measured on the board with `xmsmoke` on `/sd/home/sounds/devil_of_the_desert.xm`
  (32 channels, 466.8 s): baseline open 32.2 s, 4.38 ms per 256-frame block, worst 8.0 ms,
  seek to the middle 13.5 s; with the fixes (interpolation off) 5.9-6.4 s, 3.99-4.05 ms,
  7.6 ms, 7.9-8.6 s. The block budget is 5.8 ms (256 / 44100 s).
- Host test `sdk/xm/test/test_xmfile.c` already checks each fixture's length within 100
  frames (`:71`, `:89`) and that reading to the end ends at `frames` (`:73-75`).

## Steps

1. `git stash apply` the stash (not `pop`, until the commit is in). Remove the `TIMING`
   code from `xmfile.c`; set `XM_LINEAR_INTERPOLATION 1` in `xm_config.h`.
2. Host: `make test` (the xm tests must pass unchanged). Add one host check in
   `test_xmfile.c`: after `xmf_seek` to the middle of `tone.xm`, `xmf_tell` is that frame
   and reading to the end gives the rest (if a seek check is already there, skip this).
3. Board: build, flash (`make flash`), run `xmsmoke` on `devil_of_the_desert.xm` and note
   open time, average and worst block, seek time. Run the board files `audio` and `player`
   (and any other `.t` that plays an XM: `grep -l '\.xm' test/board/*.t`).
4. Commit with the before/after numbers in the message; then `git stash drop` the stash.
   Delete this plan file and move the 18.4.1 row to `.claude/TASKS_DONE.md` in the same commit.

## Docs

`doc/developer/xm.md`: if it states load or mixing costs, update them to the new numbers.
No user-visible change otherwise.

## Open

Heavy (32-channel) XM files still miss a block now and then: `modules/apps/player.md` Open.
