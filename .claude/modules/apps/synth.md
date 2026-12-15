# Synthesizer (`/sys/wm/synth`, task 11.9)

A WM window that plays the kernel synthesizer (11.3b) from the keyboard: one patch (waveform, level, ADSR) for all notes, an on-screen piano. What it does for the user: `doc/user/apps/gui/synth.md` (written by 11.9b). Plans: [`ui-slider.md`](../../plans/ui-slider.md) (11.9a), [`synth-app.md`](../../plans/synth-app.md) (11.9b).

## Code map

- `programs/wm/synth/synth_keys.[ch]`: pure core (key table, pitch, time curve); host test `test/test_synth_keys.c`.
- `programs/wm/synth/synth.c`: the window, the patch sliders, the held-notes table, the piano widget (keys and mouse).
- Board test `test/board/synth_app.t`; user page `doc/user/apps/gui/synth.md`.

As built: note keys work only while the piano has the focus (key-ups go to the focused widget only, so a focus loss releases every held note); Esc reaches the piano as the window's cancel widget.

## Decisions

- **2026-12-14, Synthesizer program (11.9).** A C program with widgets in a WM window (Andre's pick over a terminal program, which sees no key-ups, and Lua, which has no synth binding), with sliders for the controls (Andre's pick: a new `ui_slider`, 11.9a, also for 11.8, over a scrollbar or number fields). Waveform drop-down, sliders for Level, Attack, Decay, Sustain, Release; one patch for all notes, applied to new notes only (`ace_synth_set` can't change an envelope). Each held key plays its own note at `ACE_SYNTH_HIGH`, key up releases it; the WM's auto-repeat (a repeated key down) is ignored. Keys by USB HID code, tracker layout (Z-row lower octave C-B, Q-row upper C-C), PgDn/PgUp octave 1-7, start 4. Time sliders on a curve, ms = pos², 0-100 → 0-10,000 ms. The piano holds the focus at start; Tab to the controls, Esc back. Losing the window's focus or closing releases all held notes (the key-up would go elsewhere). Errors other than `ESTALE` shown in a status line. Pure core `synth_keys.c` (key map, pitch, curve) host-tested. Why: key-up events need the WM; one patch is enough to play and hear the synth. The rest a defaults sheet Andre accepted.
