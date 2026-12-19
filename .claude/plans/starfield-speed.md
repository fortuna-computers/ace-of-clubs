# Plan: starfield stutter (16.63a measure, 16.63b fix)

## Goal

Andre (2026-12-19): the starfield screen saver, started from Settings' Preview,
stutters visibly, which makes it unusable. Find out why with numbers (16.63a), then
fix it by the rule below (16.63b). The two subtasks share this file: 16.63a leaves it
in place and adds its results under "Results"; 16.63b deletes it.

## Decisions

modules/apps/game.md "Starfield stutter (16.63)" (measure first; no change to `game.h`;
pixel merging inside the library if the link is the limit). Nothing to add here.

## What the code does today (checked 2026-12-19)

- `programs/scrsavers/starfield/starfield.c:30-41`: each frame is `game_clear` plus one
  command per visible star: `game_pixel` (0x21, 6 bytes) or a 2x2 `game_rect` (0x27,
  11 bytes); 200 stars (`starfield_sky.h:6`), so ~1.2-1.4 KB a frame.
- `sdk/game/game_main.c:300-370` (`game_run`): fixed 60 Hz update step, at most
  `GCLOCK_MAX_STEPS` 4 per iteration (`game_internal.h:9`). It draws only when no
  frame is waiting to be shown (`GPACE_MAX_IN_FLIGHT` 1, `game_internal.h:36`);
  a "frame shown" event that does not come within `GPACE_TIMEOUT_US` (100 ms,
  `game_internal.h:37`) is given up and the loop goes on by the timer.
- Full screen uses `sdk/game/game_backend_card.c`: frames go out over SPI (1.2 MHz,
  ~150 KB/s: 1.3 KB is ~9 ms), and the card's events, "frame shown" included, come
  back on its serial TX, which still shares GPIO 44 with the USB bridge: the UART
  garbling of 16.8 (OPEN_QUESTIONS "UART garbling and the shared GPIO44", fix planned
  as 16.8b, `plans/card-uart.md`). A garbled or lost "frame shown" costs a 100 ms stall.
- Earlier figures (game.md "Open"): `gamesmoke` reached 60.0 fps with 2 frames in
  flight and measured 15-34 ms (avg 33) from the swap's write to its event; the
  library's `gametest` full screen asserts `game_fps() >= 55` with a tiny frame
  (`programs/tests/gametest/gametest.c:337`).

Suspects, in the order the numbers can tell them apart:
1. Lost/garbled "frame shown" events (gaps of 100+ ms, worse with Wi-Fi on).
2. The link: 1.3 KB plus one frame in flight misses VSyncs (gaps of 33 ms that
   grow with the star count).
3. Judder of the fixed step: a frame rate that is steady but below 60 alternates 1
   and 2 updates per frame.

## 16.63a: measure (S), then stop and report

1. New by-hand test program `programs/tests/starbench/starbench.c` (like
   `gamesmoke`: built by `kernel/main/rom.cmake`, uses `game`, with
   `programs/scrsavers/starfield/starfield_sky.c` among its sources, goes in
   `/sys/tests.tgz` like the other test programs, 16.59).
   - `starbench [-n STARS] [-s SECONDS]`: STARS 0-200 (default 200: draws the first
     STARS stars of the sky; 0 = clear only), SECONDS 1-60 (default 5). Same update,
     draw and speed as `starfield.c`, `GAME_FULLSCREEN`, quits on a key after the
     time is up or on any key before. Bad arguments: usage on stderr, exit 2.
   - It measures from its own callbacks (no library change): the time between
     consecutive `draw` calls and the number of `update` calls between them, and the
     bytes it asked for per frame (6 per pixel, 11 per rect, 2 for the clear).
   - At the end it prints one block to stdout:
     ```
     starbench: 200 stars, 5000 ms, ~1250 bytes/frame
     frames 237 (47.4 fps), updates 300, game_fps 48
     gaps ms: <=20 180, <=36 40, <=60 10, <=110 5, >110 2, max 143
     updates/frame: 0 3, 1 150, 2 80, 3 2, 4 2
     ```
2. Host test: the argument parsing and the histogram helpers if they live in a pure
   file (`starbench_stats.c`), with `make test`. No board test file: it is a by-hand
   program (add it to COVERAGE's list of by-hand programs is TEST's job; say so in
   the commit message).
3. Board runs. Ask Andre to run them at the board with the WM up (the same path as
   the Preview: the WM lends the card) and paste the output, or run them over the
   UART yourself if the runner can start the WM:
   - Wi-Fi on: `starbench -n 200`, `-n 100`, `-n 0`.
   - Wi-Fi off (`wifi off`): the same three.
   - Also start the saver from Settings' Preview and have Andre say if it looks the
     same as `starbench -n 200` (if it is worse only there, that is R3 below).
   - Note any `game: the card's event stream is out of step` lines on stderr.
4. Put the numbers under "Results" below, pick the rule that matches, commit
   (`16.63a: starbench, starfield measured`) and **stop**: tell Andre the numbers
   and the rule chosen before 16.63b is developed.

## 16.63b: fix (S), by the rule the numbers match

- **R1, lost events** (gaps >110 ms, fewer or none with Wi-Fi off): the real fix is
  16.8b (rewire). Until then, in `game_internal.h` lower `GPACE_TIMEOUT_US` to the
  smallest value (try 50 ms, then 34 ms) that removes the >110 ms gaps without lowering
  `-n 0`'s fps or causing "out of step". `sdk/game/test/` has pacing tests on
  `gpace_*` (pure): update the give-up case to the new constant.
- **R2, the link** (gaps of 21-36 ms that grow with STARS, few above 60):
  1. Full screen only: allow 2 frames in flight (`gamesmoke` did 60 fps so). Make
     `GPACE_MAX_IN_FLIGHT` a field the backend gives (card backend 2, WM window 1)
     rather than a second constant; host tests of `gpace` for 2 in flight. Measure.
  2. If not yet steady: pixel merging in `sdk/game/game_draw.c`. `game_pixel`
     appends to the last command when that command is a 0x22 (pixels, same color)
     of the same color with count < 65535, opened by the previous `game_pixel` in the
     same buffer (remember its offset; any other command, a flush or a reset ends the
     run); otherwise it starts a new 0x22 of count 1 (4 + 4 bytes; `fc_pixels` in
     `sdk/fortuna_client/fortuna_client.h:117` for the layout). Then `starfield.c`
     draws in three passes, one per color, its 1-pixel stars first and the 2x2 rects
     after. Host test in `sdk/game/test/`: consecutive same-color pixels make one
     0x22 with the right count and points; a color change, a rect between, and a
     flush each start a new one; the bytes match `fc_pixels`'. `doc/game/game-h.md`:
     one line under `game_pixel` that runs of same-color pixels are sent as one
     command (cheaper per pixel).
- **R3, only the Preview stutters**: report to Andre what differs (Settings or the WM
  drawing while the card is lent) and stop; no fix in this task.
- **R4, steady below 60** (gaps mostly in one bucket, updates/frame alternating 1 and
  2): `starfield.c` calls `game_set_fps(30)` when 60 is out of reach. Choose it from
  the numbers; do not measure at run time.

Whichever applies: rerun `starbench -n 200` (Wi-Fi on) and the Preview, put before and
after in the commit message, add the figures to game.md "Open" (replacing nothing),
and delete this file. If the board battery's `scrsaver.t`, `game.t`, `gamelua.t`
run, they must not get worse than `FAILURE.md` (game.t:22 and gamelua.t:9 fail
already).

## Docs

- 16.63a: none (`starbench` is a test program, no `doc/` page, like `gamesmoke`).
- 16.63b: `doc/game/game-h.md` only for R2.2. `doc/user/apps/gui/screensaver.md` does
  not change.

## Results (16.63a fills this in)

Measured 2026-12-19 on firmware with `starbench` (5 s each, sky seed fixed), WM up
(started from sh, as `scrsaver.t` does), card at 1.2 MHz. No "out of step" line on
stderr in any run; `wm.log` had no error.

| Run | fps | updates | <=20 | <=36 | <=60 | <=110 | >110 | max ms | upd/frame 1 / 2 / 4+ |
|---|---|---|---|---|---|---|---|---|---|
| WM, Wi-Fi on, `-n 200` (~1203 B) | 20.1 | 226 | 25 | 32 | 15 | 8 | 20 | 120 | 38 / 28 / 28 |
| WM, Wi-Fi on, `-n 100` (~603 B) | 20.4 | 230 | 25 | 39 | 13 | 5 | 20 | 130 | 36 / 31 / 25 |
| WM, Wi-Fi on, `-n 0` (2 B) | 20.3 | 221 | 31 | 34 | 7 | 9 | 19 | 120 | 44 / 22 / 29 |
| WM, Wi-Fi off, `-n 200` | 23.1 | 213 | 76 | 7 | 2 | 4 | 26 | 120 | 80 / 4 / 30 |
| WM, Wi-Fi off, `-n 100` | 12.8 | 187 | 13 | 12 | 1 | 2 | 35 | 126 | 16 / 9 / 37 |
| WM, Wi-Fi off, `-n 0` | 11.7 | 182 | 6 | 13 | 1 | 3 | 34 | 120 | 10 / 9 / 38 |
| no WM, Wi-Fi on, `-n 200` | 6.9 | 94 | 2 | 11 | 14 | 0 | 7 | 1609 | 4 / 9 / 7 |
| no WM, Wi-Fi on, `-n 0` | 10.0 | 98 | 21 | 8 | 13 | 0 | 8 | 1839 | 21 / 20 / 8 |

Reading:
- The star count changes nothing: 0 stars (a clear alone, 2 bytes) is as slow as 200
  (~1.2 KB). The link's bytes are not the limit: R2.2 (pixel merging) would not help.
- Most of the lost time is in gaps of 110-130 ms: the 100 ms give-up of
  `GPACE_TIMEOUT_US` plus a frame. A "frame shown" event does not come for about one
  frame in three to one in two, at any star count. This is R1's shape.
- But Wi-Fi off is not better (26-35 such gaps against ~20 with it on), so the
  GPIO 44 noise of 16.8 does not explain it alone, as the plan assumed.
- The frames that are acknowledged come 20-36 ms apart: one frame in flight waiting for
  an event ~33 ms after the swap (game.md "Open": gamesmoke's 15-34 ms) caps the rate at
  ~30 fps even with no event lost: R2.1 (2 frames in flight) is indicated too.
- Updates fall behind (182-230 in 5 s, not 300): `GCLOCK_MAX_STEPS` 4 drops time on
  every 120 ms gap, so the stars also slow down; R4 does not apply (no steady rate).
- Without the WM (the card opened directly) it is worse, with stalls of 1.6-1.8 s.
- Not done: the Preview comparison by eye (Andre).

### Follow-up (2026-12-19, after Andre: "sometimes fine, sometimes very slow")

The library now counts frames when `GAME_STATS` is set (`game_backend_card.c`,
`gpace.late`). 13 runs, WM up, Wi-Fi on (`-n 200` unless said):

| fps | swaps / events | given up | VSyncs between events 1 / 2 / 3 / 4+ | swap->event avg / max ms |
|---|---|---|---|---|
| 20.4 | 102 / 102 | 0 | 53 / 6 / 13 / 29 | cut off |
| 32.5 | 162 / 162 | 0 | 121 / 7 / 15 / 18 | cut off |
| 18.4 | 93 / 93 | 0 | 42 / 7 / 13 / 30 | cut off |
| 38.8 | 193 / 193 | 0 | 128 / 22 / 41 / 1 | cut off |
| 44.8 | 225 / 225 | 0 | 180 / 12 / 32 / 0 | cut off |
| 33.3 | 165 / 165 | 0 | 130 / 5 / 10 / 19 | cut off |
| 24.4 | 123 / 123 | 0 | 75 / 5 / 18 / 24 | cut off |
| 27.6 | 138 / 138 | 0 | 94 / 8 / 13 / 22 | cut off |
| 43.4 | 217 / 217 | 0 | 169 / 11 / 36 / 0 | cut off |
| 51.8 | 260 / 260 | 0 | 236 / 6 / 16 / 1 | cut off |
| 56.8 | 284 / 284 | 0 | 272 / 6 / 5 / 0 | 7 / 16 |
| 57.2 | 286 / 286 | 0 | 276 / 4 / 5 / 0 | 7 / 16 |
| 27.0 (`-n 0`) | 134 / 134 | 0 | 87 / 19 / 1 / 26 | 33 / 110 |

This overturns the reading above: **no event is lost and no frame is given up**.
Every swap gets its "frame shown"; in the slow runs the card itself shows the
frame 4 or more VSyncs (up to ~110 ms) after the swap was sent, by its own VSync
count. Good runs: 57 fps, 7 ms from swap to event. The rate varies from run to
run (18-57 fps) at the same star count, so neither the bytes, the pacing timeout
(R1) nor Wi-Fi is the cause. Left: whether the swap reaches the card late (the
kernel's gpu driver / SPI queue) or the card is slow to act on it (busy with
something, e.g. what the WM left on it); the no-WM runs (stalls of 1.6-1.8 s)
point at the card's side too. R1, R2 and R4 would not fix it; **16.63b as planned
is on hold** until Andre decides where to look next.

### Cause found (2026-12-19, temporary timing in gfx.c/gpu.c, not committed)

- In slow runs a single `spi_device_transmit` of <= 1 KB (6.8 ms of bytes at 1.2 MHz)
  took 60, 70 or 80 ms: whole 10 ms ticks (`CONFIG_FREERTOS_HZ` 100). The bus lock
  and the card's BUSY waited microseconds. The writer was always on core 1. So the
  transfer ends on time and the program's task gets the CPU back ticks later.
- The hog: the game library's audio thread (`sdk/game/game_audio.c`, `gaudio_cycle`)
  sleeps 5 ms per turn when no sound plays. ESP-IDF's `usleep` (under the kernel's
  `killable_sleep`, `kernel/proc/proc_libc.c`) **busy-waits** any sleep under one
  tick, so every game has a thread spinning at program priority. When the scheduler
  puts it on the main thread's core the run is slow; on the other core, fast.
- Check: with that sleep at 10 ms (one tick, a real `vTaskDelay`) `starbench -n 200`
  ran 59.4, 58.8, 59.0, 59.4, 59.6, 59.4 fps (6 of 6; updates 300 each).

16.63b's rules R1-R4 do not apply. The fix is Andre's choice:
A. Game library only: the audio thread's idle wait at least one tick (or blocked until
   a sound starts).
B. Kernel: `killable_sleep` sleeps at least one tick instead of busy-waiting under a
   tick (every program; a 1 ms sleep becomes 10 ms).
C. `CONFIG_FREERTOS_HZ` 1000 (build/infrastructure; wider effects).

Original pick (superseded by the follow-up): Rule picked: **R1** (shorter give-up), with **R2.1** (2 frames in flight full screen)
after it; not R2.2. Open for Andre before 16.63b: why the events are lost with Wi-Fi
off as well (the card not sending them, or the library dropping them), which a
counter of events received against frames sent in `game_backend_card.c` would tell.

## Open

- Whether `starbench` joins the battery (like `gamesmoke`, game.md "Open").
