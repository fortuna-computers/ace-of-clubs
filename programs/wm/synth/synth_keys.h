// Pure core of the synthesizer program (task 11.9b): the computer-keyboard
// layout, the pitch of a note and the time sliders' curve. No ui, no ace calls.
#ifndef SYNTH_KEYS_H
#define SYNTH_KEYS_H

#include <stdint.h>

#define SYNTH_KEYS 25   // C of the octave up to the C two octaves above it

// The note (0..SYNTH_KEYS-1, 0 = C of the current octave) a USB HID key code
// plays, or -1 for a key that plays nothing.
int synth_key_note(int hid);

// The character printed on the key of the computer keyboard that plays note
// (an upper-case letter or a digit), or 0 for a note outside 0..SYNTH_KEYS-1.
char synth_note_letter(int note);

// Frequency of a note in equal temperament (A4 = 440 Hz), rounded to an
// integer: note n of octave o is MIDI 12 * (o + 1) + n.
uint32_t synth_note_hz(int octave, int note);

// A time slider's position 0..100 (clamped) to milliseconds: pos * pos, so the
// short times get the fine part of the slider and 100 is 10 s.
int synth_slider_ms(int pos);

#endif
