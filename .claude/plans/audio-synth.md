# Plan: synthesizer (11.3b1, 11.3b2)

Two DEVELOP sessions, one commit each, in order. Both need 11.2c (mixer,
`kernel/audio.h`, `kernel/audio/mixer.c`) and 11.3a (beep, `<ace/audio.h>`,
`doc/developer/ace/ace-audio.md`): read `kernel/audio.h` and
`sdk/include/ace/audio.h` first; if either is missing, stop.

## Goal

16 synthesizer channels mixed by the kernel: square, sine, triangle or noise,
each with an ADSR envelope, allocated by priority with stealing, reached by
programs through `ace_synth_play`, `ace_synth_set`, `ace_synth_release`.

## Decisions

- `.claude/modules/kernel/audio.md`: "Synthesizer as built (11.3b)" (all the
  behavior), "Audio API and beep (11.3a)", "Synthesizer", "Channel allocation
  by priority", "Stolen channels", "Mixer (11.2c)" (source registration).
- What the code needs beyond the entries:
  ```c
  // sdk/include/ace/audio.h (added to 11.3a's header)
  #define ACE_SYNTH_CHANNELS 16
  enum { ACE_SYNTH_SQUARE, ACE_SYNTH_SINE, ACE_SYNTH_TRIANGLE, ACE_SYNTH_NOISE };
  enum { ACE_SYNTH_LOW, ACE_SYNTH_HIGH };
  #define ACE_SYNTH_HZ_MIN   20
  #define ACE_SYNTH_HZ_MAX   20000
  #define ACE_SYNTH_TIME_MAX 10000   // ms, each of attack, decay, release
  typedef struct {
      uint16_t attack_ms, decay_ms, release_ms;
      uint8_t  sustain;              // 0-100, % of the note's level
  } ace_adsr_t;
  int ace_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level);
  int ace_synth_set(int handle, uint32_t hz, int level);
  int ace_synth_release(int handle);

  // kernel/audio.h (kernel side; negative errno returns, like proc_kill)
  int  synth_play(int owner, int prio, int wave, const synth_adsr_t *env,
                  uint32_t hz, int level);   // handle >= 0 or -errno
  int  synth_set(int owner, int handle, uint32_t hz, int level);
  int  synth_release(int owner, int handle);
  void synth_release_owner(int owner);      // proc, at exit
  int  synth_busy(void);                    // channels in use, for kshell
  ```
  `synth_adsr_t` has the same layout as `ace_adsr_t` (`_Static_assert` in
  the `proc_ace_audio.c` wrapper, like `proc_ace_i2c.c:11`). `owner` is a
  pid; kshell uses owner 0.
- Handle: `generation << 4 | channel` (generation 1..0x7FFFFFF, wraps to 1,
  bumped each time a channel is taken), so it is always >= 16 and >= 0.
  Errors, in this order: handle < 16 → `EINVAL`; owner differs → `EPERM`;
  generation differs or the channel is free → `ESTALE`. `play`: bad prio,
  wave, hz, level (0-100) or a time > 10,000 / sustain > 100 → `EINVAL`;
  LOW with no free channel → `EBUSY`; mixer not started → `ENODEV`. `release`
  on a releasing note → `ESTALE`.
- Level 100 = amplitude 8000. Envelope in Q16 of the level, advanced per
  sample; attack from the current value (0 for a new note) to 1.0, decay to
  sustain, release to 0 from wherever it is. Times of 0 jump. Sustain 0: at
  the end of decay the channel is free.
- `set`: new hz takes effect at once (the phase keeps going, no click); the
  level ramps over the next block.
- Stolen note: the channel keeps a 44-sample (~1 ms) linear fade of the old
  voice's last sample value mixed with the new note's attack; simplest form:
  `fade_from` (the old output) decays to 0 over 44 samples, added to the new
  voice's output.
- Oscillators: 32-bit phase, `inc = hz * 2^32 / 44100`. Square ±1, triangle
  from the phase, sine from a 256-entry `int16_t` table (no interpolation;
  generated at init or a `const` table), noise: 16-bit Galois LFSR (taps
  0xB400) stepped each time the phase wraps. Output mono, added to L and R.
- "Oldest": a 32-bit start counter per channel (taken from a global counter
  at play).
- Locking: `synth.c` holds a `portMUX_TYPE`; the fill takes it once per block
  around `synth_core_fill`; API calls take it around the core calls. The core
  never allocates. A `play` calls `audio_wake()` after unlocking.

## 11.3b1: kernel synthesizer (one commit)

1. `kernel/audio/synth_core.c` + `synth_core.h` (private, pure C, no
   FreeRTOS/ESP-IDF headers): `synth_core_t` (16 channels + counters),
   `synth_core_init`, `_play`, `_set`, `_release`, `_release_owner`,
   `_busy`, and `bool synth_core_fill(synth_core_t *, int32_t *acc, size_t
   nframes)` (adds into acc; false when no channel sounds). Same signatures
   as the kernel calls, plus the core pointer.
2. `kernel/audio/synth.c`: one static core, the lock, `audio_add_source("synth",
   fill)` called from `audio_init` before the task starts (as 11.2c does for
   the test source); the `kernel/audio.h` calls with header comments in the
   style of the rest of `audio.h` (they generate
   `doc/internals/modules/kernel-audio.md`).
3. kshell (`kernel/kshell/kshell_audio.c`): `audio` gains `synth N of 16
   channels busy`; `audio synthtest` queues a C-major scale (C4..C5, 8 notes,
   square, 200 ms each, sustain 0 envelopes so each ends alone) and prints
   `synthtest: plays after kshell exits`. kshell freezes the mixer and
   gives no timer, so the scale runs from a one-shot `esp_timer` in
   `synth.c` (`synth_demo_start()`, declared in 11.2c's private
   `audio_test.h`) that plays the next note every 250 ms, owner 0 (the
   kernel), LOW priority.
4. Host tests `kernel/audio/test/test_synth.c` (add to `test/host.mk` like
   `test_mq_buf`, `-I . -I audio`):
   - play returns handles >= 16, distinct; 16 LOW plays fill it, the 17th →
     -EBUSY; a HIGH then steals: the oldest LOW's handle → -ESTALE on
     release, `busy` stays 16;
   - stealing order: with one LOW releasing and older LOW held, HIGH takes
     the releasing one; all 16 HIGH → the 17th HIGH takes the oldest HIGH;
   - owner: release/set with another owner → -EPERM; handle 3, -1 → -EINVAL;
   - release twice → second -ESTALE; `set` during release → 0;
   - sustain 0: after attack+decay samples the channel is free and its
     handle → -ESTALE; fill returns false when all are free;
   - envelope: attack 10 ms reaches ~8000 at level 100 (square) after 441
     samples; release 10 ms reaches 0 after 441 more;
   - `release_owner(7)` releases only pid 7's notes (they finish after the
     release time, the others keep sounding);
   - sine 441 Hz: zero crossings ~2 per 100 samples over 1 s (±2);
     noise: not constant, within ±8000;
   - argument checks: hz 19 / 20001, level 101, wave 4, prio 2, attack 10001,
     sustain 101 → -EINVAL; env NULL → the default (attack 5 ms);
   - generation wrap: force the counter near the top, play, handle > 0;
   - a steal's fade: the first sample after a steal is within one step of
     the old voice's last output (no jump > 8000/44 + the new attack's step).
5. Board: `test/board/test_kshell.py` `test_audio_synth` (next to 11.2c's
   `test_audio_mixer`): `audio` shows `synth 0 of 16`; `audio synthtest`;
   leave; enter within 1 s: `audio` shows `synth 1 of 16` (or 2); after 3 s
   `synth 0 of 16`. Run that file, then the full battery once.
6. Docs: `doc/internals/modules/kernel-audio.md` regenerated/updated from the
   header; `doc/user/kshell.md` (`audio synthtest`, the synth line);
   `.claude/modules/kernel/audio.md` Code map (`synth_core.c/h`, `synth.c`,
   `test/test_synth.c`); `.claude/modules/kernel/kshell.md`;
   `.claude/COVERAGE.md` (host test, board test; "Checks by hand": the scale
   sounds clean, no click between notes).
7. Commit (`git add -A`, "Audio: 11.3b1 kernel synthesizer..."); mark 11.3b1
   done in `TASKS.md` (Part 2); keep this plan file (11.3b2 still uses it). Push.

## 11.3b2: program calls (one commit)

1. `kernel/proc/proc_ace_audio.c` (11.3a's file if it made one; else new):
   `proc_ace_synth_play/set/release` with `owner = proc_self()` (the caller's
   pid, `kernel/proc.h:143`), map -errno to `errno`, return -1. Rows in
   `sdk/symbols.txt` under 11.3a's `<ace/audio.h>` section. Bump
   `ACE_API_VERSION` only if 11.3a did not already reserve these calls (read
   its comment in `sdk/include/ace.h:12`).
2. Exit cleanup: call `synth_release_owner(rec->info.pid)` in `proc.c` where
   the leftovers are closed (`end_self` ~line 314, the spawn failure path
   ~line 525, and `stop_all` ~line 682 for forced stops), outside the table
   lock. One helper in `proc_files.c`'s `proc_close_leftovers` is enough if
   `proc_leftovers_t` (`proc_own.h:67`) gets a `pid` field: prefer that.
3. `sdk/include/ace/audio.h`: the declarations above, with comments (they
   are the source of `doc/developer/ace/ace-audio.md`'s sections).
4. `/sys/tests/synthtest` (`programs/tests/synthtest/`, built like
   `wifitest`): prints `ok`/`FAIL <what>` lines and a total like `fdtest`.
   Checks: bad arguments → EINVAL each; play/set/release → 0; double release
   → ESTALE; 16 LOW + 1 → EBUSY; HIGH steals → old handle ESTALE; sustain-0
   note → ESTALE after `usleep` past its decay; modes: `synthtest child H`
   (releases handle H of the parent → EPERM, exit 0 if so); `synthtest hold`
   (plays 4 notes, sustain 100, prints their handles, exits without
   release); `synthtest play` (a slide 880→220 Hz with `ace_synth_set` every
   10 ms, then a chord, for the ear). No program call reads the busy count,
   so the cleanup check goes through kshell (step 5).
5. Board: `test/board/synth.t` runs `synthtest` (all ok, including the
   `child` EPERM mode). `test/board/test_kshell.py` `test_synth_exit_cleanup`
   (`.t` files can't drive kshell): `synthtest hold` in sh, wait 1 s, enter
   kshell, `audio` shows `synth 0 of 16` (the 50 ms release ended), leave.
   Run both, then the full battery once.
6. Docs: `doc/developer/ace/ace-audio.md` (the three calls, constants, the
   envelope, errors, limits, a short example: a fire-and-forget "pew" with
   `set`); `.claude/modules/kernel/audio.md` Code map (`proc_ace_audio.c`,
   synthtest); `.claude/COVERAGE.md` (`synth.t`; "Checks by hand":
   `synthtest play` slides smoothly, no zipper noise); `doc/internals/processes.md`
   if it lists what exit frees: the synth notes.
7. Commit (`git add -A`, "Audio: 11.3b2 ace_synth_* calls..."), delete this
   plan file, move 11.3b to Part 2 of `TASKS.md`. Push.

## Open

- Provisional (OPEN_QUESTIONS "Synth numbers"): level 100 = ±8000, default
  envelope 5/0/100/50 ms, 1 ms steal fade, no sine interpolation. Revisit when
  heard (11.9).
- No Lua binding (5.2).
