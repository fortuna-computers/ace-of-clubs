# 16.39b: the I2S format follows the speaker setting

Goal: make both outputs play clean. The 16.39a table (OPEN_QUESTIONS "Audio
wiring unknowns", fifth round) shows no I2S format serves both: the headphones
(PCM5102) are clean only at 32-bit slots with 16-bit data (Philips), the
speaker (NS4168) at 16/16 Philips (24/24 and 32/32 too) and silent at 32/16.
Andre's pick (2026-12-15): the speaker is always connected and the headphones
come and go, so the format follows the existing speaker on/off setting:

| setting | format | who plays |
|---|---|---|
| speaker on (default) | 16-bit slots, 16-bit data, Philips | the speaker; the headphones are silent |
| speaker off | 32-bit slots, 16-bit data, Philips | the headphones; the amp's CTRL is low |

Decisions: `modules/kernel/audio.md`, "Audio quality (16.39)" and its follow-up
"Output format follows the speaker (16.39b)" (this plan's decision). Table and
background: OPEN_QUESTIONS "Audio wiring unknowns".

## Design

- The switch lives in the driver, in `i2s_out_speaker(bool on)` (mechanism
  next to the amp pin it already owns); the audio module and everything above
  (`audio_set_speaker`, `ace_audio_set_speaker`, `volume speaker`, the WM's
  speaker icon, the saved `/sd/var/speaker`) stay as they are.
- Order: speaker off = CTRL low first, then 32/16; speaker on = 16/16 first,
  then CTRL high (the amp never sees the wrong format).
- Same state again = no reconfiguration (no needless gap).
- The data stays 16-bit Philips in both settings, so the mixer's frames and
  the mono mixdown (decision 4: the left slot plays on no output) need no
  change. `i2s_out_write`'s guard changes from "format is the default" to
  "data is 16-bit Philips"; the slot width is not the writer's business.
- Boot: `i2s_out_init` starts with the speaker format (16/16) and the amp on,
  as today's default; the mixer applies the saved setting (`speaker_load`
  then `i2s_out_speaker`), so a saved "off" switches at boot, before any sound.
- The switch stops and restarts the clocks for a few ms: a click on the
  headphones when toggling is expected (OPEN_QUESTIONS 11.6, XSMT). Not a
  bug to fix here.
- Sweep (16.39a): `audio sweep` ends by restoring the format of the current
  speaker setting, not a fixed 24/16 (the driver exports
  `i2s_out_restore_format()`, or `set_format` is called with the setting's
  numbers; pick the smaller). Keep it a diagnostic.
- Stats: `slot_bits` shows the real slot width (16 or 32); kshell `audio`
  already prints the format line.
- Default volume: the framing is right now, so 50 (gain 0.25, -12 dB) is
  loud on the speaker and the headphones. Andre listens at 50 on both and
  says whether to lower it; changing `AUDIO_VOLUME_DEFAULT` (`kernel/audio.h`)
  is then one line plus the pages that quote 50 (`grep -rn "50" doc/ | grep -i volume`).

## Steps

1. `kernel/drivers/i2s_out/i2s_out.c`: the format table (speaker on/off ->
   slot bits), `SLOT_BITS` goes; `i2s_out_init` configures 16/16 and the clock
   multiple 384 for both (16-bit slot at 384 works, 16a); `i2s_out_speaker`
   switches as above, under the driver lock; a failed switch is logged
   (`set_format ...: <err>`) and the old setting stays. `i2s_out_write`'s
   guard as above.
2. `kernel/drivers/i2s_out.h`: update the header comment (format per output,
   the mono reason, pins) and the `i2s_out_speaker` comment ("the headphones
   play only with the speaker off"); document the switch's click.
3. `kernel/kshell/kshell_audio.c`: `sweep` restores the current setting's format.
4. Docs: `doc/user/apps/shell/volume.md` (the "headphones always play" line:
   they play only with the speaker off), `doc/internals/drivers/drv-i2s_out.md`
   is generated from the header; `doc/internals/modules/kernel-audio.md` and
   the Settings/WM speaker text if they say the headphones always play
   (`grep -rn "headphones" doc/`). `.claude/modules/kernel/audio.md` Code map line
   for `i2s_out`, if any.

## Tests

- Host: `make test` (nothing new: the driver is not host-testable).
- `audio.t`: after `volume speaker off` and `volume speaker on` the kshell is
  not needed; check `audio`'s format line through `kshell-drive.sh` once by
  hand: off -> `16-bit data in 32-bit slots`, on -> `... 16-bit slots`, and
  `timeouts 0`. Add a board check in `audio.t` only if a program can read the
  slot width (`ace_audio_*` has no call for it: do not add one for this).
- `make board-test BOARD_TEST_ARGS="audio synth"`.
- By ear (Andre, a check by hand, add to COVERAGE "Checks by hand"): speaker
  on, play a WAV and a MOD at volume 50: clean, no wrap-around distortion;
  `volume speaker off` with the headphones plugged in: clean, the speaker
  silent; toggle both ways at runtime: one click, then clean.

## After

If the left slot is ever found to play (the 16.39a table did not run the
`left`/`right` rows), the mono mixdown can go in its own task. XM (16.39c/d)
is independent of this.
