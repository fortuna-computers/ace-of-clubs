# Plan: synthesizer program `synth` (11.9b)

One DEVELOP session, one commit. Needs 11.9a (`ui_slider`, plan
[`ui-slider.md`](ui-slider.md)) and 11.3b2 (`ace_synth_play/set/release` in
`sdk/include/ace/audio.h`, plan [`audio-synth.md`](audio-synth.md)): check that both
`ui_slider_new` (`sdk/ui/ui.h`) and `ace_synth_play` exist first; if either
is missing, stop.

## Goal

A WM window that plays the synthesizer from the keyboard: pick a waveform,
a level and an ADSR envelope, hold keys to play notes, see them light up on
an on-screen piano (which can also be clicked).

## Decisions

- `.claude/modules/apps/synth.md`: "Synthesizer program (11.9)" (all the
  behavior). Also `.claude/modules/kernel/audio.md` "Synthesizer as built
  (11.3b)" for the calls' errors and limits.
- What the code needs beyond the entry:
  - Pure core `programs/wm/synth/synth_keys.[ch]` (no ui, no ace calls):
    ```c
    #define SYNTH_KEYS 25                 // C of the octave up to C two octaves up
    int      synth_key_note(int hid);     // 0..24, or -1 for a key that plays nothing
    uint32_t synth_note_hz(int octave, int note);   // equal temperament, A4 = 440, rounded
    int      synth_slider_ms(int pos);    // pos 0..100 -> pos * pos ms
    ```
    The key table is data (`{hid, note}` pairs), USB HID codes:
    lower row Z 0x1D=0, S 0x16=1, X 0x1B=2, D 0x07=3, C 0x06=4, V 0x19=5,
    G 0x0A=6, B 0x05=7, H 0x0B=8, N 0x11=9, J 0x0D=10, M 0x10=11;
    upper row Q 0x14=12, 2 0x1F=13, W 0x1A=14, 3 0x20=15, E 0x08=16,
    R 0x15=17, 5 0x22=18, T 0x17=19, 6 0x23=20, Y 0x1C=21, 7 0x24=22,
    U 0x18=23, I 0x0C=24. Note n at octave o is MIDI `12*(o+1) + n`,
    hz = 440 · 2^((midi-69)/12), rounded to the nearest integer.
  - Octave 1..7, start 4 (so N plays A4 = 440 Hz). PgDn/PgUp (HID 0x4E/0x4B)
    step it; the Octave label shows "Octave 4 (C4-C6)".
  - Initial patch: Square; Level 50; slider positions Attack 2 (4 ms),
    Decay 10 (100 ms), Sustain 50 (%), Release 17 (289 ms). Each slider's
    label shows the value in its unit ("Attack 4 ms", "Sustain 50 %").
  - Held notes: a small table of `{hid or mouse, handle, note}` (at most 8:
    six keys of the keyboard's rollover plus the mouse). Key down: a hid
    already in the table is the WM's auto-repeat, ignore it; else
    `ace_synth_play(ACE_SYNTH_HIGH, wave, &env, hz, level)` and store. Key
    up: `ace_synth_release(handle)`, drop the row; `ESTALE` is not an error.
    The octave used is the one at key down, so changing octave while
    holding does not move or leak notes.
  - Window `UI_FOCUS` lost and window close: release every held note,
    clear the piano's lit keys.
  - Piano widget (a custom `ui_widget_new` proc, focusable, focused at
    start): 15 white keys (C to C, two octaves) and 10 black keys over them;
    lit keys drawn in the theme's selection color. Mouse down on a key plays
    it (black keys win where they overlap white ones), mouse up releases it;
    no glissando on drag. It handles the note keys, PgUp/PgDn and their key
    ups; Esc anywhere in the window refocuses the piano (window-level
    unhandled key); Tab moves through the controls as usual.
  - Status line (a label at the bottom): empty normally; on a failed call
    other than `ESTALE`, "play: <strerror>" (e.g. no mixer, `ENODEV`).
  - Program: `/sys/wm/synth`, no arguments (`synth x` → "usage: synth", exit
    2); no WM → "synth: can't reach the window manager: ...", exit 1 (as
    `calc`). Window title "Synthesizer".

## Steps

1. Module file `.claude/modules/apps/synth.md` exists (written by PLAN with
   the decision): add its Code map (files below) in this commit.
2. `programs/wm/synth/synth_keys.[ch]` and host tests
   `programs/wm/synth/test/test_synth_keys.c`, a block in `test/host.mk` like
   `test_calc_std` (`-lm`). Cases: every table key maps to its note; an
   unmapped hid (Enter 0x28, A 0x04, 0) → -1; `synth_note_hz(4, 9)` = 440,
   `(4, 0)` = 262, `(5, 0)` = 523, `(1, 0)` = 33, `(7, 24)` = 8372;
   `synth_slider_ms` 0 → 0, 10 → 100, 100 → 10000.
3. `programs/wm/synth/synth.c`: main, window, layout top to bottom: Waveform
   drop-down + Octave label; five rows of label + slider (Level 0-100,
   Attack/Decay/Release 0-100 positions through `synth_slider_ms`, Sustain
   0-100); the piano; the status line. Build line in `kernel/main/rom.cmake`
   like `set(program_sources_calc ${ACE_UI})`, plus `synth_keys.c`.
4. `programs/etc/start.menu`: `Synthesizer = /sys/wm/synth` under
   `[Accessories]`.
5. Board: `test/board/synth_app.t` (named so it does not clash with 11.3b2's
   `synth.t`), modeled on `test/board/calc.t`: usage (exit 2), no WM (exit
   1), the window "Synthesizer" listed by `wm list` and gone after the
   program is killed, then `wm list` shows 0 windows. Run it, `make test`,
   then the full battery once.
6. Docs: `doc/user/apps/gui/synth.md` (what it does, the key map as a
   picture of the two rows, octave keys, Esc/Tab, the controls; screenshot
   with `kernel/tools/screenshot.py` if the WM runs), a row in
   `doc/user/apps/gui/README.md`; `.claude/COVERAGE.md` (`synth_app.t`;
   "Checks by hand": play by ear: chords, each waveform, slow attack and
   long release, octave ends, auto-repeat does not retrigger, Alt+Tab away
   while holding a key silences it; and the 11.3b "Synth numbers" to judge,
   OPEN_QUESTIONS).
7. Commit (`git add -A`, "Synth: 11.9b synthesizer program"), delete this
   plan, move 11.9 to Part 2 of `TASKS.md`. Push.

## Open

- Provisional (OPEN_QUESTIONS "Synth program patch"): the patch is not
  saved between runs; the initial values above.
- Integer Hz in `ace_synth_play` detunes low notes (C1 = 32.70 Hz plays at
  33, ~16 cents sharp; above C4 under ~3 cents). Only matters if Andre
  hears it; a finer pitch unit would be an 11.3b API change.
