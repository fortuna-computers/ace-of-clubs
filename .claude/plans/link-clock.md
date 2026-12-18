# Plan: link clock smoke test (16.5a)

## Goal

Find out how fast the SPI link to the graphics card can run now that BUSY exists, with no
change to the card: a setting that overrides the clock the card advertises, a speed and
integrity check, and a sweep over 2, 4, 8 and 16 MHz. **This is a smoke test: run the
sweep, write the report, then stop and report to Andre.** Raising the card's advertised
clock is the card project's job (prompt A in the audit report).

Background and why: `.claude/reviews/16.5-card-offload-audit.md` (section "The link is
the bottleneck"); decision `modules/apps/gui.md` "Card offload audit (16.5)".

## Facts checked in the code

- `kernel/gfx/gfx.c:350-352`: at boot, a card speaking our protocol sets the clock to its
  `max_spi_clock_khz` (1200 today). No other caller in gfx; `gpu_set_clock` is also used
  by kshell's `gpu clock KHZ` (`kernel/kshell/kshell_gpu.c:156-174`).
- `kernel/drivers/gpu/gpu.c:250`: `gpu_set_clock` accepts 100..80000 kHz, rebuilds the
  SPI device, keeps the old clock if the new one fails; `gpu_clock()` gives the actual
  clock (`spi_device_get_actual_freq`).
- `kernel/main/main.c:42`: `gfx_init()` runs **before** the SD card is mounted (`:79`),
  so a setting in `/sd/etc/system.conf` cannot be read inside `gfx_init`.
- Settings: `config_get(section, key, dflt, buf, size)` (`kernel/config.h:45`); the user
  sets one with `config set gpu.clock_khz 8000` (`doc/user/apps/shell/config.md`).
- Card side (read-only facts): SPI0 slave set up for 10 MHz (`BAUD`,
  `~/prj/fortuna-graphics-card/src/comm/pico2/comm_pico2.c:42`), interrupt receive from
  an 8-byte FIFO, overruns counted in `rx_overruns` (`:56`, printed on the card's debug
  log, if Andre has it connected).

## Decisions

DECISIONS `modules/apps/gui.md` "Card offload audit (16.5)". What the code needs:
- Setting `gpu.clock_khz`: decimal kHz, 100..80000; unset or empty: the card's figure.
  A bad value logs `gpu.clock_khz = "<v>": not a clock in kHz (100..80000); keeping
  <n> kHz` and is ignored. A good one logs `SPI clock <actual> kHz (gpu.clock_khz;
  the card advertises <n> kHz)`.
- It stays as a documented setting after the test (useful to go back to a safe clock if
  a later card advertises too much). Andre removes it from his `system.conf` after the
  sweep.

## Steps

1. **Apply the setting after the SD mount.** In `kernel/gfx/`: `void
   gfx_apply_clock_setting(void)` in `gfx.h` (one line of doc comment: "after the SD card
   is mounted: gpu.clock_khz, if set, overrides the card's advertised clock"); called in
   `main.c` right after the SD mount block (before `audio_init`). It reads the setting,
   validates it, calls `gpu_set_clock`, logs as above. No card: does nothing (log at
   debug level).
2. **Speed and integrity check: `gputest speed`.** A new mode of
   `programs/tests/gputest/gputest.c` (graphics mode, like its other checks): send
   `fc_raw_pixels` of the whole 640x480 screen in a known pattern (e.g. stripes per
   color) 4 times (~600 KB), then an echo (`fc_echo`) with a counter, and wait for its
   answer. Print one line:
   `gputest speed: 614400 bytes in 4.1 s, 150 KB/s at 1200 kHz; echo ok`
   (`echo bad`/`echo missing` when the answer is wrong or does not come within 2 s: lost
   bytes desync the card's parser). Exit status 0 only with `echo ok`. The clock comes
   from `ace_gpu_info` or the info query, whichever the program already uses (grep it).
3. **Sweep script `kernel/tools/link-clock-sweep.sh`.** For each clock in `1200 2000 4000
   8000 16000` (arguments override): `kshell-drive.sh` (or the battery runner's way of
   typing into sh) runs `config set gpu.clock_khz N`, resets the board, waits for the
   prompt, runs `/sys/tests/gputest speed` 3 times, then `make board-test
   BOARD_TEST_ARGS="gfx gpu wm term imgview mdview"` (timed). Collect per clock: the
   speed lines, battery passed/failed, wall time, and counts of `out of step`, `resync`
   and `garbled` in the debug console log. Print a table at the end; unset the setting
   at the end (also on Ctrl-C, `trap`). Keep the debug link's known garbling in mind
   (STATUS "UART input garbling"): run with Wi-Fi off (`config set wifi.enabled no`
   first, restored at the end) so link losses are not confused with UART noise.
   Check how `test/board/run.py` resets the board and reuse that, not a new way.
4. **Docs (same commit):** `doc/user/configuration.md` (the `gpu.clock_khz` row);
   `doc/internals/graphics-card.md` (the clock: advertised, the override, the note that
   BUSY guards the queue but not the card's FIFO); `doc/internals/modules/kernel-gfx.md`
   (the new function, if that page lists gfx's functions); the `gputest` page if one
   exists (grep `doc/` for `gputest`).
5. **Run the sweep** on the board (needs `TEST.lock` like the battery) and write the
   results into the audit report: a new section "16.5a results" (the table, the highest
   clean clock, any `rx_overruns` Andre reads from the card log), and fill in prompt A's
   FILL IN fields.
6. **Stop and report to Andre**: the table and the recommended clock. Do not change
   `GPU_DEFAULT_CLOCK_KHZ` or anything else from the results.

## Tests

- Host: if gfx has host tests, a test of the setting's parsing (valid, empty, `abc`,
  `99`, `80001`, `8000x`): put the parsing in a small pure function so it can be tested.
- Board: `gfx.t` gets `/sys/tests/gputest speed` with `~ gputest speed: .* echo ok`
  (at the default clock, so the battery stays valid); `config.t` checks
  `config set gpu.clock_khz abc` is accepted by `config` (it does not validate) and the
  boot log line is not needed in the battery.
- The full battery must pass at the default clock before the commit (no setting).

## Open

- Whether 16 MHz is worth trying: the card's SPI is set up for 10 MHz and the RP2350's
  slave limit is about its peripheral clock / 12; the sweep reports what happens.
- If overruns appear already at 2-4 MHz: prompt A becomes "DMA receive", and the report
  says so.
