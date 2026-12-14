# Plan: I2S audio output (11.2a smoke test, 11.2b driver)

Two subtasks, each its own DEVELOP session and commit. **11.2a stops after
its commit and reports to Andre**, who listens; 11.2b starts only after his
report. Neither can go in the unattended queue (11.2a needs ears; 11.2b uses
11.2a's answer).

## Goal

Sound out of the I2S audio kit: first a test tone that proves the wiring
(11.2a), then the kernel driver the mixer (11.2c) will write to (11.2b).

## Decisions

- Design: `.claude/modules/kernel/audio.md` (hardware table, "Mixer rate",
  "First hardware test", "Output switching is manual").
- Driver interface: `.claude/modules/kernel/drivers.md`, DECISIONS
  "I2S audio output driver (11.2)".
- Pins: BCK GPIO 40, LRCK (WS) GPIO 41, DIN (DOUT on the ESP32) GPIO 42, no
  MCLK; amp CTRL GPIO 2 (high = speaker on). `doc/internals/hardware.md`.
- What the code needs beyond the entries:
  - ESP-IDF's std-mode I2S (`driver/i2s_std.h`, component `esp_driver_i2s`,
    already in `kernel/main/CMakeLists.txt` PRIV_REQUIRES). Check the calls
    against the installed headers (`$IDF_PATH/components/esp_driver_i2s/include/driver/`):
    `i2s_new_channel`, `i2s_channel_init_std_mode`, `i2s_channel_enable`,
    `i2s_channel_write`, `i2s_channel_disable`, `i2s_del_channel`;
    `I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER)`,
    `I2S_STD_CLK_DEFAULT_CONFIG(44100)`,
    `I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)`.
  - Slot width: 16-bit data in **32-bit slots** (`slot_cfg.slot_bit_width =
    I2S_SLOT_BIT_WIDTH_32BIT`, BCK = 64 fs = 2.8224 MHz) by default. The
    PCM5102 has no SCK pin and makes its clock from BCK; 64 fs locks most
    reliably. 11.2a can also try 16-bit slots (32 fs); 11.2b hard-codes the
    one Andre reports working (32-bit if both work).
  - DMA ring (11.2b): `dma_desc_num = 6`, `dma_frame_num = 256` (~35 ms
    buffered); `auto_clear = true` (alias of `auto_clear_after_cb` in
    `i2s_common.h`) so the DMA sends zeros when nobody writes.
  - Write timeout 1000 ms; past it `i2s_out_write` returns `ESP_ERR_TIMEOUT`.
  - Test amplitude: ±2000 (about -24 dBFS): quiet on headphones.

- **Andre's decision after 11.2a (2026-12-14):** the driver does a mono mixdown: `i2s_out_write` keeps taking stereo L,R frames and writes (L+R)/2 into both slots (the left slot is dead on the hardware; if it gets fixed, switch to real stereo inside the driver only). Slots: Philips, 24-bit slots with 16-bit data (BCK 48 fs, `mclk_multiple = I2S_MCLK_MULTIPLE_384`), replacing the "32-bit slots" default above. Both outputs play at that setting (speaker a bit faint; master volume compensates). Doc and `hardware.md` should say the audio output is mono. 11.2b's `audio tone` must also check this by ear (`audio tone 440 500` sounds on both).
- **11.2a heard (Andre, 2026-12-14):** 32-bit slots: headphones play (both ears) from the right slot only (`left` = silence), speaker silent. 16-bit slots (`both`): speaker only. 16-bit `left`: nothing, `right`: speaker plays: both outputs use the right slot only. 11.2b's slot width is undecided (headphones 32, speaker 16). Third round: 24-bit slots (needs `mclk_multiple = I2S_MCLK_MULTIPLE_384`) play on both outputs; msb variants too, at different levels. Candidate for 11.2b: Philips, 24-bit slots, left slot is dead at 24 too (right-slot-only hardware); 11.2b must put the audio on the right slot (see the question to Andre); may need the amp and the DAC to be run at different widths, which one I2S channel cannot do (ask Andre).

## 11.2a Smoke test (S, Sonnet)

A temporary kshell command, following `kernel/kshell/kshell_test.h` (read
it: one file, one prototype there, one row in `kshell.c`'s table, section
`"test"`). kshell freezes the other tasks but interrupts run, so I2S DMA
works and the kshell task may block in `i2s_channel_write`.

1. `kernel/kshell/kshell_test_tone.c`: `void kshell_test_tone(int argc, char **argv)`.
   Usage `tone [both|left|right] [16|32]` (defaults `both 32`; anything else
   prints the usage).
   - Configure GPIO 2 as output (`gpio_config`), set it high.
   - Make a TX channel (I2S0, master; MCLK unused, BCK 40, WS 41, DOUT 42,
     DIN unused), std Philips mode, 44.1 kHz, 16-bit data, stereo, slot
     width per the argument; enable it.
   - Play 3 s of a 440 Hz square wave, ±2000: a phase accumulator over
     44100 samples a second (not a fixed half-period, which gives 441 Hz),
     written in blocks of e.g. 512 frames from a static buffer; the unused
     channel is 0 in `left`/`right` modes. Stop early on Ctrl-C if kshell's
     console offers a check for it (see how `ls`/`cat` stop; skip if not).
   - Disable and delete the channel, set GPIO 2 low, print
     `tone: 132300 frames, slot 32, both` or the failing call and its
     `esp_err_to_name`. Every error path cleans up (channel deleted, GPIO 2 low).
2. Declare it in `kshell_test.h` (replace "No tests at the moment."), add the
   table row with help `  tone [both|left|right] [16|32]  3 s of 440 Hz on the I2S audio\n`.
3. `make` (quiet) and `make test`; flash; run `tone` once through
   `kernel/tools/kshell-drive.sh "kshell" "tone@5"` to see it prints the
   frame count with no error. (The battery is not needed: no other code changes.)
4. Commit and push ("Audio: 11.2a smoke test, temporary kshell tone").
   Keep the plan file. Mark 11.2a done in `TASKS.md` only after Andre's report.
5. **Stop and report to Andre**, asking him to run in kshell, with headphones
   in the DAC's jack and the speaker on the amp:
   - `tone` and `tone both 16`: does each sound, in the headphones and in the speaker?
   - `tone left`, `tone right`: which one does the speaker play? (Headphones:
     left ear / right ear as expected?)
   - Any click when the tone starts or stops.
   Record the answers in OPEN_QUESTIONS "Audio wiring unknowns", item (1)
   (keep the BEEP item (2) for 11.3a), and the slot width that works in
   this plan's Decisions (for 11.2b).

## 11.2b Driver (S, Sonnet)

1. `kernel/drivers/i2s_out.h`, header comments in the style of
   `drivers/gpu.h` (they become the doc page):
   ```c
   esp_err_t i2s_out_init(void);   // 44.1 kHz 16-bit stereo, clocks on, speaker on
   esp_err_t i2s_out_write(const int16_t *frames, size_t nframes); // interleaved L,R; blocks
   void      i2s_out_speaker(bool on);   // GPIO 2, the amp's CTRL
   bool      i2s_out_speaker_on(void);
   ```
   Plus, for the kshell status, a small stats call:
   `void i2s_out_stats(i2s_out_stats_t *out)` with `frames` (written since
   boot, `uint64_t`), `timeouts`, `slot_bits`, `rate`.
   Errors: `ESP_ERR_INVALID_STATE` before init (or after a failed init);
   `ESP_ERR_INVALID_ARG` for `frames == NULL` with `nframes > 0`;
   `ESP_ERR_TIMEOUT` (counted) past 1 s. `nframes == 0` is `ESP_OK`.
   One writer is the design (the mixer); a mutex anyway keeps two writers'
   blocks whole and the stats consistent.
2. `kernel/drivers/i2s_out/i2s_out.c`: the channel setup from 11.2a with
   the DMA ring and `auto_clear` from Decisions; `ESP_LOGI` once at init
   (pins, rate, slot width), `ESP_LOGE` naming the failing call. Add
   `"../drivers/i2s_out"` to `SRC_DIRS` in `kernel/main/CMakeLists.txt`.
3. `kernel/main/main.c`: `i2s_out_init()` after `i2c_init()`/the clock
   block; on failure `say(tty, "Audio output setup failed (see the debug console)\n")`
   and go on.
4. kshell: delete `kshell_test_tone.c`, its row and its prototype (back to
   "No tests at the moment."). Add a permanent `audio` command in a new help
   section `"audio"` ("Audio output (I2S) commands:\n"), handler in
   `kernel/kshell/kshell_audio.c` + `kshell_audio.h` (like `kshell_gpu.*`):
   - `audio`: `rate 44100, slot 32, frames N, timeouts N, speaker on`
   - `audio tone HZ MS`: square wave at ±2000 through `i2s_out_write`
     (HZ 20..20000, MS 1..10000; else the usage), prints the frames written
   - `audio speaker on|off`
5. Tests:
   - Board: in `test/board/test_kshell.py`, `test_audio_command`: enter,
     read `audio`'s frame count, run `audio tone 440 200`, read it again:
     grew by at least 8820 (200 ms; the clocks' own silence isn't counted,
     only written frames); `audio speaker off` then `audio` shows
     `speaker off`, then `on` again; no output line contains "error". Run
     `make board-test BOARD_TEST_ARGS="test_kshell.py"` (check the README
     for the exact form) plus the full battery once before the commit.
   - No host test: no pure logic worth one.
   - `.claude/COVERAGE.md`: the new board test; under "Checks by hand":
     `audio tone 440 500` sounds in the headphones and speaker; `audio
     speaker off` silences only the speaker; no pop at boot.
6. Docs (same commit):
   - New `doc/internals/drivers/drv-i2s_out.md` (follow `drv-gpu.md` and
     `.claude/DOCUMENTATION.md`), a row in `doc/internals/drivers/README.md`,
     and the landing list in `doc/README.md` if it lists driver pages.
   - `doc/internals/hardware.md`: drop "no audio driver yet" / "(no driver
     yet)" (lines ~63 and ~89), name the driver.
   - `doc/user/kshell.md`: the `audio` command in the Commands table.
   - `doc/internals/boot.md` if it lists the init steps.
   - `.claude/modules/kernel/drivers.md`: a section `## I2S audio output
     (kernel/drivers/i2s_out/)` with a Code map (header, `i2s_out.c`,
     `kshell_audio.c`) pointing to the doc page; `audio.md`'s "Not built
     yet" line becomes "Driver built (11.2b); mixer and API not yet".
   - `.claude/modules/kernel/kshell.md`: the "audio" section in its list.
7. Commit (`git add -A`), delete this plan file in the same commit, move
   11.2a and 11.2b to Part 2 of `TASKS.md`.

## Open

- Which channel the speaker plays and whether 16-bit slots work: answered
  by 11.2a (OPEN_QUESTIONS "Audio wiring unknowns").
- If the PCM5102 pops at boot when the clocks start, XSMT on a GPIO (11.6)
  is the fix; note it there, don't fix it here.
