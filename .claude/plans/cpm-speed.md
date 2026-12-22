# Plan: `cpm -m MHZ` and Start menu "CP/M (slow)" (18.8.6)

One S task. Goal: games such as CatChum run at a playable speed from the Start menu.
Decisions: `modules/apps/cpm.md`, "CP/M speed limit (18.8.6)".

## What exists

- RunCPM already throttles: `cpuDelayInstructions` (`runcpm/globals.h:341`, `CPU_SPEED` 0 = off)
  is passed to `Z80run` (`runcpm/cpu1.h:1049`), which every N instructions sleeps up to the end
  of a 10 ms slice. BDOS 254 sets the same variable (`runcpm/cpm.h`, `F_SETCPUSPEED`).
- **Its clock is wrong here.** `abstraction_ace.h:18` has `millis()` = `clock() / 1000`. On the
  board `clock()` is the process's CPU time (`sdk/symbols.txt:227`, `kernel/proc/proc_libc.c:175`)
  and `CLOCKS_PER_SEC` is 1000, so `millis()` counts CPU *seconds* and every slice sleeps the
  full 10 ms. Make `millis()` return `CLOCK_MONOTONIC` milliseconds (as `_kbhit` computes them).
- `cpm.c` rejects any argument (`argc != 1`, exit 2). The Start menu passes arguments
  (`programs/etc/start.menu`).

## Steps

1. `abstraction_ace.h`: fix `millis()`.
2. `cpm.c`: accept `-m MHZ`, an integer 1-20. Anything else (no value, not a number, out of
   range, extra argument) prints `usage: cpm [-m MHZ]` and exits 2. With `-m`, set
   `cpuDelayInstructions = MHZ * K` before `runcpm_main`; `K` is a named constant
   (instructions per 10 ms per MHz). No change to vendored files.
3. Calibrate `K`: 1 MHz is a quarter of today's flat-out speed (about 4 MHz: 30000 MBASIC `FOR`
   iterations in about 3 s), so `-m 1` should take about 12 s and `-m 2` about 6 s. Start near
   K = 1000 and measure on the board. Sleeps are rounded to FreeRTOS ticks
   (`killable_sleep`): if `-m 1` or `-m 2` cannot get within 25% of the target by choosing `K`,
   stop and report to Andre before changing `runcpm/cpu1.h`.
4. `programs/etc/start.menu`, `[Emulators]`, below `CP/M`:
   `CP/M (slow) = /sys/wm/term /sys/sh/cpm -m 2`.
5. `doc/user/apps/shell/cpm.md`: Synopsis and Description (the option), Speed section (what `-m`
   means, approximate; BDOS 254 overrides it; keyboard waits are unaffected), the Start menu
   sentence (both entries; a `/sd/etc/start.menu` line for another speed).
6. `modules/apps/cpm.md`: Code map line for `cpm.c` (the option). `COVERAGE.md`: the new test,
   and the hand check "Start > Emulators > CP/M (slow), `D:`, `CATCHUM` is playable".

## Tests

In `test/board/test_cpm.py` (`start_cpm` gets an argument string):

- Usage: `cpm -m`, `cpm -m 0`, `cpm -m 21`, `cpm -m x`, `cpm -m 2x`, `cpm x` each print the usage line and
  return status 2.
- `cpm -m 1` reaches `E0>`, and an MBASIC `FOR` loop takes at least twice as long as in plain
  `cpm` (use a shorter loop than 30000 to keep the battery fast; compare the two, no absolute
  times).
- `grep -rn "start.menu\|Emulators" test/ programs/wm/wm` for anything that counts menu entries.

## Open

- 2 MHz for the slow entry is provisional (OPEN_QUESTIONS "CP/M slow speed"). Andre tries
  CatChum; the number is only in `start.menu`.
