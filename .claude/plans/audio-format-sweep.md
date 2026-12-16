# 16.39a: I2S format sweep (diagnosis)

Goal: find the I2S frame format at which the headphones (PCM5102) and the
speaker (NS4168) play a full-scale sine cleanly, so 16.39b can fix the driver.
This is a hardware smoke test: build the tool, run it with Andre listening,
record what he hears, **stop and report**. No driver fix in this task.

Decisions: `modules/kernel/audio.md`, "Audio quality (16.39)". Background:
OPEN_QUESTIONS "Audio wiring unknowns" (the 11.2a listening rounds).

## What we know (2026-12-15, Andre on the board)

- Headphones: clean only at master volume 4-10 % (gain (v/100)², so 1/600
  to 1/100 of full scale); garbled above. The speaker is never clean.
- Everything is bad (beep, synth, WAV, MP3, MOD), so it is below the mixer.
- Driver today (`kernel/drivers/i2s_out/i2s_out.c:55-62`): Philips, 16-bit
  data in 24-bit slots (BCK = 48 fs), MCLK multiple 384, mono mixdown.
- Reading: the receivers see our samples ~2⁷ too loud (a bit offset in the
  frame), so loud samples wrap. Not proven: that is what this task checks.

## Steps

1. Driver, diagnostic calls in `kernel/drivers/i2s_out.h` (kernel-internal,
   documented as "diagnostic, kshell only"):
   - `typedef enum { I2S_OUT_PHILIPS, I2S_OUT_MSB, I2S_OUT_PCM } i2s_out_fmt_t;`
   - `esp_err_t i2s_out_set_format(int slot_bits, int data_bits, i2s_out_fmt_t fmt);`
     slot 16/24/32, data 16/24/32 with data <= slot, else `ESP_ERR_INVALID_ARG`.
     Disables the channel, reconfigures clock and slots
     (`i2s_channel_reconfig_std_clock` / `_slot`; MCLK multiple 384 for
     24-bit slots, 256 otherwise; `I2S_STD_{PHILIPS,MSB,PCM}_SLOT_DEFAULT_CONFIG`),
     re-enables. `i2s_out_set_format(24, 16, I2S_OUT_PHILIPS)` restores
     today's setting.
   - `esp_err_t i2s_out_write_raw(const void *buf, size_t bytes);` writes
     bytes as they are (frames in the current data width), no mixdown,
     same lock and timeout as `i2s_out_write`.
   - `i2s_out_stats_t` gains `data_bits` and `fmt` so `audio` shows them.
   - `i2s_out_write` refuses (`ESP_ERR_INVALID_STATE`) while the format is
     not the default, so the mixer never sends 16-bit frames into a 32-bit
     channel.
2. kshell `audio sweep SLOT DATA FMT [left|right|both]` in
   `kernel/kshell/kshell_audio.c`: a 1 kHz sine at -48, -42, ... 0 dBFS (9
   steps, 1 s each, 150 ms silence between), printing `-48 dB` etc. as each
   step starts, then restores the default format (also on a write error).
   `left`/`right` put the sine in one slot and zeros in the other; default
   `both`. Bypasses the mixer and the master volume (kshell freezes the mixer
   task, as `audio tone` already relies on: `kshell_audio.c:70`). The sine
   is built for the data width (16-bit samples, or 24/32-bit left-aligned in
   int32). Usage line and `doc/user/kshell.md` row updated.
3. Host test for the sine/level generator if it is split into a pure
   function (peak at 0 dBFS = full scale of the data width, -6 dB = half,
   `left` leaves the other slot zero).
4. `make`, flash, check `audio sweep 24 16 philips` sounds like today
   (distorted early), then hand the listening table to Andre.

## Listening table (Andre fills it; post it to #claude per the Slack memory)

Volume does not matter (the sweep bypasses it). For each row, run it with
headphones on and the speaker on (`audio speaker on`), noting per output the
**first level that distorts** (or "clean to 0", or "silent"). Then the best
row again with `left` and `right`.

| # | command | headphones | speaker |
|---|---|---|---|
| 1 | `audio sweep 32 16 philips` | | |
| 2 | `audio sweep 32 32 philips` | | |
| 3 | `audio sweep 16 16 philips` | | |
| 4 | `audio sweep 24 16 philips` (today) | | |
| 5 | `audio sweep 24 24 philips` | | |
| 6 | `audio sweep 32 16 msb` | | |
| 7 | `audio sweep 32 32 msb` | | |
| 8 | `audio sweep 16 16 msb` | | |

Interpretation, for the report: a row clean to 0 dB on an output is that
output's format. Distortion starting ~6 dB higher per row points at the bit
offset moving, a sign the right row is near. A speaker distorted already at
-48 dB on every row is electrical (supply, CTRL level, speaker): report
"hardware" with the options in the decision entry, and stop.

## Tests

- `make test` (host), `make`; the board battery is not needed (no behavior
  change while the format is the default), but `audio.t` and `synth.t` are
  quick: `make board-test BOARD_TEST_ARGS="audio synth"`.

## Docs

- `kernel/drivers/i2s_out.h` comments (the page `doc/internals/drivers/drv-i2s_out.md`
  is generated from them); `doc/user/kshell.md` (`audio sweep`).
- Record the filled table in OPEN_QUESTIONS "Audio wiring unknowns" (fifth
  round), and in the commit message.

## After

16.39b (driver fix) is planned by PLAN from the table: set the format, drop
the mono mixdown if a left slot plays (decision 4), recheck the default
volume. Keep `audio sweep` as a diagnostic.
