# Synthesizer

![The Synthesizer window](img/synth.png)

## What it does

Plays the computer's synthesizer from the keyboard. Open it from the Start menu:
**Programming**, **Synthesizer**, or run `synth` (no arguments).

## How to use it

### Playing

The piano at the bottom has the keyboard focus when the window opens. Hold a key
to play a note and release it to let it fade; several keys at once make a chord
(the keyboard's rollover limits this to about six). The keys follow the tracker
layout, two rows of a piano:

```
 upper octave (C5 to C6 at octave 4)
    2 3   5 6 7
   Q W E R T Y U I

 lower octave (C4 to B4 at octave 4)
    S D   G H J
   Z X C V B N M
```

The bottom row of each pair is the white keys; the row above it (the numbers, and S D G H J) holds the black ones. `N`
plays A4 (440 Hz) at the starting octave.

- **PgUp / PgDn** change the octave, 1 to 7 (the label shows the range, for
  example "Octave 4 (C4-C6)"). Notes already held keep their pitch.
- You can also click the on-screen piano: a note plays while the button is down.
  Keys that are playing light up, and each key of the piano shows the letter of
  the computer key that plays it.
- The piano keeps the keyboard focus: the sliders and the waveform drop-down
  work by mouse and don't take it, so the keys play wherever you click in the
  window. When the window loses the keyboard (Alt+Tab) every note stops.

### The sound

- **Waveform**: square, sine, triangle or noise.
- **Level**: the loudness of a note, 0 to 100.
- **Attack**, **Decay**, **Release**: the times of the envelope. The sliders are
  not linear: the time in milliseconds is the position squared, so the left part
  has fine steps and the far right is 10 seconds.
- **Sustain**: the level the note holds while the key is down, as a percent of
  the level.

A change applies to the notes you start afterwards, not to the ones playing.
The settings are not saved: each run starts with a square wave, level 50, attack
4 ms, decay 100 ms, sustain 50 % and release 289 ms.

The line under the piano is empty unless something went wrong, for example
`play: No such device` when the computer has no audio. Only 16 notes sound at
once; a new note takes over the oldest releasing one. Pitches are whole hertz,
so the lowest notes are slightly sharp (C1 plays at 33 Hz instead of 32.7).

See [`ace_synth_play`](../../../developer/ace/ace-audio.md) for the calls the
program uses.
