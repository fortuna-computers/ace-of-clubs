# Plan: audio mixer (11.2c)

One DEVELOP session, one commit. Needs 11.2b (the `i2s_out` driver, plan
[`audio-i2s.md`](audio-i2s.md)): read `kernel/drivers/i2s_out.h` first; if 11.2b isn't in
the tree, stop.

## Goal

A kernel task that mixes the sound sources into the I2S driver: sums them,
applies the master volume, never clips, and writes nothing (the driver plays
silence) when no source is active. No real source exists yet (beep, synth
and PCM are 11.3a-c); a built-in test source proves it on the board.

## Decisions

- DECISIONS "Mixer (11.2c)" in `.claude/modules/kernel/audio.md` (module,
  registration, idle, volume, limiter, saving, task). Also "Mixer rate" and
  "Master volume only" there.
- What the code needs beyond the entry:
  ```c
  // kernel/audio.h
  #define AUDIO_RATE        44100
  #define AUDIO_BLOCK       256      // frames per mixed block
  #define AUDIO_MAX_SOURCES 8
  #define AUDIO_VOLUME_MAX  100
  #define AUDIO_VOLUME_DEFAULT 50
  #define AUDIO_VOLUME_FILE "/sd/var/volume"   // one line, "50\n"

  // Adds nframes interleaved L,R samples (16-bit range) into acc.
  // Runs in the mixer task: must not block. Returns false when silent.
  typedef bool (*audio_fill_fn)(int32_t *acc, size_t nframes);

  esp_err_t audio_add_source(const char *name, audio_fill_fn fill); // before audio_init
  esp_err_t audio_init(void);          // reads AUDIO_VOLUME_FILE, starts the task
  void      audio_wake(void);          // a source has sound: task or ISR
  esp_err_t audio_set_volume(int v);   // 0..100, saves AUDIO_VOLUME_FILE
  int       audio_get_volume(void);

  typedef struct {
      bool     running;       // false = idle (waiting for audio_wake)
      uint64_t blocks;        // blocks mixed and written since boot
      uint64_t limited;       // blocks where the limiter lowered the gain
      uint32_t timeouts;      // i2s_out_write timeouts
      int      volume;
  } audio_stats_t;
  void audio_stats(audio_stats_t *out);
  ```
  Errors: `audio_add_source` after `audio_init` → `ESP_ERR_INVALID_STATE`; a
  ninth → `ESP_ERR_NO_MEM`; NULL name/fill → `ESP_ERR_INVALID_ARG`; each logs.
  `audio_init` when `i2s_out` isn't up → `ESP_ERR_INVALID_STATE` (check with
  a zero-frame `i2s_out_write`, which returns INVALID_STATE before init, or a
  stats field if 11.2b added one). `audio_set_volume` out of range →
  `ESP_ERR_INVALID_ARG`; a failed save (no SD) is logged, the volume
  still applies, and it returns that error so a caller can say "not saved"
  (11.3d makes the save deferred and drops this error).
  It writes only when the value changed. `audio_wake` before init: no-op.
- Task: `audio_mix`, priority 10, pinned to core 1, 4 KB stack; static
  buffers (`int32_t acc[2*AUDIO_BLOCK]`, `int16_t out[2*AUDIO_BLOCK]`).
- Idle: a block where every fill returned false ends the run; the task then
  `ulTaskNotifyTake(pdTRUE, portMAX_DELAY)`. `audio_wake` uses
  `xTaskNotifyGive` or, in an ISR (`xPortInIsrContext()`),
  `vTaskNotifyGiveFromISR` + yield. Registration needs no lock: the table is
  frozen when the task starts.
- Volume gain in Q16: `g = v*v*65536/10000`; the target gain is read once a
  block and the applied gain ramps linearly from the last block's to it over
  the block (no zipper click).
- Limiter, per block after the volume: `peak` = max |sample|. If
  `peak * lim > 32767` then `lim = 32767 / peak` (Q16), applied as a linear
  ramp from the previous block's `lim`; else `lim` rises toward 1.0 by
  `1/35` of full each block (~200 ms at 5.8 ms a block), capped at 1.0.
  Then each sample is clamped to ±32767 (the ramp's start may still poke
  over). Count `limited` when `lim < 1.0` for the block.
- Driver timeouts: `ESP_LOGW` on the first and every 100th, go on.
- Saving: not in `system.conf` (Andre, 2026-12-14: the volume isn't a
  setting to edit by hand, and the slider of 11.8 would rewrite that file
  constantly). `AUDIO_VOLUME_FILE` holds one line, the number; the write
  (`mkdir /sd/var` accepting `EEXIST`, then `open` O_WRONLY|O_CREAT|O_TRUNC,
  like `kernel/config/config.c:176,205`) runs in the caller's task, never the
  mixer's. Boot reads it with `mix_parse_volume` (trailing `\n` allowed); a
  missing file uses `AUDIO_VOLUME_DEFAULT` silently, a bad one logs and uses it.

## Steps

1. `kernel/audio/mix.c` + `kernel/audio/mix.h` (private): pure C, no
   FreeRTOS or ESP-IDF headers, so it builds on the host.
   - `typedef struct { uint32_t gain_q16; uint32_t lim_q16; } mix_state_t;`
     (`mix_init` sets the volume gain for 50 and lim = 1.0).
   - `bool mix_block(mix_state_t *s, const int32_t *acc, int16_t *out,
     size_t nframes, uint32_t target_gain_q16)`: volume ramp, limiter,
     clamp; returns true if the limiter acted.
   - `uint32_t mix_volume_gain(int v)`.
   - `int mix_parse_volume(const char *s)`: "0".."100", else -1.
   The source loop (zero `acc`, call each fill, OR the actives) lives in
   `mixer.c`; keep it a small function `mix_sources(...)` in `mix.c` taking
   the table as an array of function pointers, so idle detection is
   host-testable too.
2. `kernel/audio.h` (header comments in the style of `kernel/ipc.h`: they
   become `doc/internals/modules/kernel-audio.md`) and
   `kernel/audio/mixer.c`: the table, the task, wake, volume (a
   `portMUX`/atomic int for the target, read once a block), stats under a
   spinlock (`portENTER_CRITICAL`, they are a few words), the volume file's read
   and write. `ESP_LOGI` once at init: sources registered, volume, core,
   priority. Add `"../audio"` to `SRC_DIRS` in `kernel/main/CMakeLists.txt`.
3. Test source, `kernel/audio/test_source.c` (declared in a private
   `kernel/audio/audio_test.h`): a 440 Hz square wave at ±2000 for 1 s,
   registered by `audio_init` itself (it is part of the module, before the
   task starts). `void audio_test_arm(void)` sets a frame countdown of 44100
   and calls `audio_wake()`; the fill returns false once it reaches 0.
4. `kernel/main/main.c`: `audio_init()` after the SD mount (after line ~71,
   before `net_init`); on failure `say(tty, "Audio mixer not started (see
   the debug console)\n")`. `i2s_out_init()` stays where 11.2b put it.
5. (Dropped: no `[audio]` section in `programs/etc/system.conf`; the volume
   lives in `AUDIO_VOLUME_FILE`, see Decisions.)
6. kshell (`kernel/kshell/kshell_audio.c` from 11.2b):
   - `audio` gains a second line: `mixer idle, volume 50, blocks N, limited N`
     (`running` when not idle).
   - `audio mixtest`: `audio_test_arm()`, prints `mixtest: armed, plays 1 s
     after kshell exits` (kshell freezes the mixer task while it runs).
   - `audio volume [N]`: show, or set (prints `not saved: <err>` on a save
     error). 11.3d adds the program API and the `volume` command; this one is
     for checks.
   - `audio tone` (11.2b) keeps writing the driver directly: safe, the mixer
     is frozen while kshell runs. Add one comment saying so.
   Update the help rows.
7. Tests:
   - Host (`kernel/audio/test/test_mix.c`, add to `test/host.mk` like
     `test_mq_buf`, flags `-I . -I audio`):
     - two sources of +10000 at volume 100 → out = 20000, not limited;
     - volume 0 → all zeros; volume 100 → out equals acc (within ±1);
     - volume 50 → ~0.25 × acc after the ramp's block;
     - ramp: from 100 to 0, the first block falls monotonically, the next is 0;
     - two full-scale sources (2 × 32767) → every sample within ±32767 and
       `mix_block` returns true; the next quiet blocks raise `lim` back to
       1.0 within 35-36 blocks;
     - a -40000 peak is clamped to -32767 (negative side);
     - `mix_sources`: no sources → inactive and acc all zero; one active, one
       inactive → active; both inactive → inactive;
     - `mix_parse_volume`: "0", "100", "50" ok; "101", "-1", "", "5x" → -1.
   - Board (`test/board/test_kshell.py`, `test_audio_mixer`): enter; `audio`
     shows `mixer idle`, read `blocks`; `audio mixtest`; leave; sleep 2 s;
     enter; `audio` shows `mixer idle` and blocks grew by 165..190 (1 s =
     ~172, plus the block that found it silent); `audio volume 30`, `audio`
     shows `volume 30`, `audio volume 50` restores it (accept a `not saved`
     line when the board has no SD card: the test is about the value). Leave. Run `make board-test BOARD_TEST_ARGS="test_kshell.py"`
     (check `test/board/README.md` for the form), then the full battery once.
   - `.claude/COVERAGE.md`: the host test and the board test; "Checks by
     hand": `audio mixtest` plays 1 s of tone after leaving kshell, with no
     click at its start or end; volume survives a reboot.
8. Docs (same commit):
   - New `doc/internals/modules/kernel-audio.md` from `audio.h` (follow
     `kernel-ipc.md` and `.claude/DOCUMENTATION.md`), a row in
     `doc/internals/modules/README.md`, and in `doc/README.md` if it lists
     the module pages.
   - `doc/internals/kernel-overview.md` (and `boot.md` if it lists the init
     steps): the audio module and where it starts.
   - `doc/user/kshell.md`: `audio mixtest`, `audio volume`, the mixer line.
   - `doc/user/files.md` (or the page listing `/sd`'s layout; `grep -rl
     "/sd/var" doc/`): `/sd/var/volume`, the saved master volume.
   - `.claude/modules/kernel/audio.md`: replace "Not built yet: this file
     holds the design..." with "Driver (11.2b) and mixer (11.2c) built; API
     (11.3) not yet", and add a `## Code map` (`audio.h`, `mixer.c`, `mix.c`/`mix.h`,
     `test_source.c`/`audio_test.h`, `test/test_mix.c`) pointing to the doc page.
   - `.claude/modules/kernel/kshell.md`: the new `audio` subcommands.
   - `.claude/design.md`'s module index: the audio module (`kernel/audio/`).
9. Commit (`git add -A`, "Audio: 11.2c mixer task..."), delete this plan
   file in the same commit, move 11.2c to Part 2 of `TASKS.md`. Push.

## Open

- Provisional numbers (OPEN_QUESTIONS "Audio mixer numbers"): priority 10 on
  core 1, the squared volume curve, default 50, ~200 ms limiter release.
  Revisit when the beep and synth are heard.
- If boot without an SD card should still remember the volume (e.g. NVS):
  not now; the volume file is on the SD card.
