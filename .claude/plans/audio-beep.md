# Plan: beep (11.3a)

One DEVELOP session, one commit. Needs 11.2b (`kernel/drivers/i2s_out.h`)
and 11.2c (`kernel/audio.h`, plan [`audio-mixer.md`](audio-mixer.md)): read `kernel/audio.h`
first; if the mixer isn't in the tree, stop.

## Goal

The system beep: a kernel source in the mixer, a program call `ace_beep`,
the card's BEEP line (GPIO 38), a `beep` program, and the GUI terminal's
bell. Only `ace_beep` of the audio API is exported now.

## Decisions

- `.claude/modules/kernel/audio.md`, DECISIONS "Audio API and beep (11.3a)"
  (the whole API's shape, the beep, the pin); "Mixer (11.2c)" for the source
  interface. `.claude/modules/kernel/drivers.md` "BEEP pin".
- What the code needs beyond the entries:
  ```c
  // kernel/audio.h (added)
  // Plays the system beep (880 Hz, 100 ms) through the mixer; a beep while
  // one plays starts it over. Safe from an ISR.
  // ESP_ERR_INVALID_STATE: audio_init did not succeed.
  esp_err_t audio_beep(void);
  // audio_stats_t gains: uint32_t beeps;   // audio_beep calls that played

  // sdk/include/ace/audio.h (new)
  // Plays the system beep and returns at once. ENODEV: no audio (the mixer
  // did not start).
  int ace_beep(void);
  ```
  `ACE_API_VERSION` stays 1 (v1 not frozen).
- Constants in `beep.c`: `BEEP_HZ 880`, `BEEP_FRAMES 4410` (100 ms),
  `BEEP_FADE 220` (5 ms, linear), `BEEP_AMP 8000`. Same sample on L and R.
- Sine: a phase accumulator (`uint32_t`, step = `BEEP_HZ * 2^32 / 44100`)
  into a 256-entry `int16_t` quarter- or full-period table built once at
  init (`sinf`), nearest entry; no `sinf` per sample in the mixer task.
- Restart: `audio_beep` bumps a `volatile uint32_t` request counter and
  calls `audio_wake()`; the fill function, at the start of each block,
  compares it with the last one seen and, if it changed, calls
  `beep_gen_start` (frame 0, the fade-in again; the phase is kept). One
  writer each way, no lock: comment why. A restart mid-beep jumps from full
  level to the fade-in's start: accepted (rare, 100 ms tone).
- Pin: `#define PIN_BEEP GPIO_NUM_38` moves from `gpu.c` to `beep.c`:
  `gpio_config` input, `GPIO_PULLDOWN_ENABLE`, `GPIO_INTR_POSEDGE`;
  `gpio_install_isr_service(0)` accepting `ESP_ERR_INVALID_STATE` (as
  `kernel/drivers/gpu/gpu.c:125`); `gpio_isr_handler_add(PIN_BEEP, ...)`
  whose handler calls `audio_beep()` (IRAM_ATTR like gpu's `edge_isr`).
  Order: the pin is set up in `beep_init()`, called by `audio_init()` after
  the mixer task exists (so an early edge finds a valid task to wake).

## Steps

1. `kernel/audio/beep_gen.c` + `beep_gen.h` (private, pure C, host-built):
   ```c
   typedef struct { uint32_t pos; uint32_t phase; } beep_gen_t;  // pos == BEEP_FRAMES: silent
   void beep_gen_init_table(void);                   // the sine table
   void beep_gen_start(beep_gen_t *g);               // pos = 0
   bool beep_gen_fill(beep_gen_t *g, int32_t *acc, size_t nframes); // adds; false when silent
   ```
   The envelope: ramp 0→1 over the first `BEEP_FADE` frames, 1→0 over the
   last `BEEP_FADE`. A block that ends the beep returns true (it added
   samples); the next returns false.
2. `kernel/audio/beep.c`: the source (`audio_add_source("beep", fill)` —
   check 11.2c's order: sources are added before `audio_init` starts the
   task; if 11.2c's `audio_init` registers its own test source internally,
   do the same for beep, called from `audio_init`), the request flag,
   `audio_beep`, the counter for `beeps`, `beep_init()` with the pin and
   ISR. On a pin setup error: `ESP_LOGE` naming the call; audio still runs
   (only the line is lost). `ESP_LOGI` once: "beep: 880 Hz 100 ms, BEEP
   line GPIO 38".
3. `kernel/drivers/gpu/gpu.c`: delete `PIN_BEEP`, its `gpio_config` block
   (lines ~104-112) and the BEEP part of the init log line (~178). Update
   `kernel/drivers/gpu.h`'s comments if they mention BEEP (grep).
4. `kernel/proc/proc_ace_audio.c`: `int proc_ace_beep(void)` mapping
   `ESP_ERR_INVALID_STATE` → `ENODEV` (follow `proc_ace_i2c.c`).
   `sdk/symbols.txt`: a `# <ace/audio.h>` block with `ace_beep proc_ace_beep`.
   `sdk/include/ace/audio.h` as in Decisions.
5. `programs/sh/beep/beep.c`: no arguments (any argument: `usage: beep`,
   exit 2); `ace_beep()`; on -1 `beep: <strerror>` to stderr, exit 1; else 0.
   Check `kernel/main/rom.cmake` picks the folder up by itself (it globs
   `programs/sh/<prog>/`); add `beep` to the list in `programs/README`.
6. `programs/wm/term/term.c`: `ui_on(app.term, UI_TERM_BELL, on_bell, NULL)`
   next to the other `ui_on` calls (~line 454); `on_bell` calls `ace_beep()`
   and ignores its error (the widget already flashes).
7. kshell (`kernel/kshell/kshell_audio.c`): `audio beep` calls
   `audio_beep()` and prints `beep: armed, plays after kshell exits`;
   the mixer status line gets `beeps N`. Help row.
8. Tests:
   - Host `kernel/audio/test/test_beep.c` (add to `test/host.mk` like 11.2c's
     `test_mix`): one beep fills exactly 4410 non-silent frames then returns
     false; first sample 0 (or within the first fade step), the samples at
     `BEEP_FADE` reach ~±8000, peak never over 8000; last frame near 0;
     L == R; a restart at frame 2000 makes the beep last 2000 + 4410 frames;
     filling with nframes that don't divide 4410 (256) ends correctly; an
     idle generator adds nothing to acc.
   - Board, new `test/board/audio.t`: `$ beep` (no output), `$ echo $?` → 0;
     `$! beep x` → `usage: beep`. (Read `test/board/README.md` for the .t
     syntax; `sh.t` shows it.)
   - Board, `test/board/test_kshell.py` `test_audio_beep`: enter, read
     `beeps` and `blocks` from `audio`; `audio beep`; leave; sleep 1 s;
     enter; `beeps` grew by 1, `blocks` by 17..22. Leave.
   - Run `make test`, the two board files, then the full battery once.
   - `.claude/COVERAGE.md`: the host test and both board tests; "Checks by
     hand": `beep` sounds (headphones and speaker), no click at its ends;
     in `term`, `printf '\a'` beeps and flashes; with the card's setup menu
     (Ctrl+F12) Bell = audible and `[init] session = sh`, `printf '\a'` on
     the card's terminal beeps through the I2S output: note whether the
     card's own buzzer also sounds (OPEN_QUESTIONS "Audio wiring unknowns"
     item 2; record the answer there and close the item).
9. Docs (same commit):
   - New `doc/developer/ace/ace-audio.md` (follow `ace-i2c.md` and
     `.claude/DOCUMENTATION.md`): `ace_beep` only; a row in
     `doc/developer/ace/README.md` and in `doc/README.md`'s tree.
   - New `doc/user/apps/shell/beep.md` (follow `i2c.md`), listed where the
     shell programs are (its README and `doc/README.md`).
   - `doc/internals/modules/kernel-audio.md` (from 11.2c): `audio_beep`,
     the beep source, the BEEP line.
   - `doc/internals/hardware.md` (line ~88) and
     `doc/internals/graphics-card.md`: the BEEP line plays a fixed 100 ms
     beep per rising edge, read by the audio module.
   - `doc/developer/gui/ui-term.md` (the bell) and the `term` app page: the
     bell beeps and flashes.
   - `doc/user/kshell.md`: `audio beep`.
   - `.claude/modules/kernel/audio.md` Code map: `beep.c`, `beep_gen.c/h`,
     `test/test_beep.c`, `proc_ace_audio.c`; status line "API: beep (11.3a)".
   - `.claude/modules/kernel/syscalls.md` if it lists the `<ace/AREA.h>`
     headers: add `audio`.
10. Commit (`git add -A`, "Audio: 11.3a beep ..."), delete this plan file
    in the same commit, move 11.3a to Part 2 of `TASKS.md`. Push.

## Open

- The beep's numbers (880 Hz, ±8000, 5 ms fades) are unheard: OPEN_QUESTIONS
  "Beep numbers".
- A card with its 2N7000 buzzer fitted may sound twice with Bell = audible:
  answered by the hand check (step 8).
