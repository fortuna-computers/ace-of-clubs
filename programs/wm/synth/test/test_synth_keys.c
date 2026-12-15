// Host tests for the synthesizer program's pure core (task 11.9b).
#include <assert.h>
#include <stdio.h>

#include "synth_keys.h"

int main(void)
{
    // Every table key maps to its note, each note has one key.
    static const int hids[SYNTH_KEYS] = {
        0x1D, 0x16, 0x1B, 0x07, 0x06, 0x19, 0x0A, 0x05, 0x0B, 0x11, 0x0D, 0x10,
        0x14, 0x1F, 0x1A, 0x20, 0x08, 0x15, 0x22, 0x17, 0x23, 0x1C, 0x24, 0x18, 0x0C,
    };
    for (int n = 0; n < SYNTH_KEYS; n++)
        assert(synth_key_note(hids[n]) == n);
    // Keys that play nothing: Enter, A, no key, Space, PgUp, a huge code.
    assert(synth_key_note(0x28) == -1 && synth_key_note(0x04) == -1);
    assert(synth_key_note(0) == -1 && synth_key_note(0x2C) == -1);
    assert(synth_key_note(0x4B) == -1 && synth_key_note(100000) == -1);

    // The letters printed on the piano: Z row, then S D G H J for the black keys.
    assert(synth_note_letter(0) == 'Z' && synth_note_letter(1) == 'S' && synth_note_letter(11) == 'M');
    assert(synth_note_letter(12) == 'Q' && synth_note_letter(13) == '2' && synth_note_letter(22) == '7');
    assert(synth_note_letter(24) == 'I' && synth_note_letter(-1) == 0 && synth_note_letter(25) == 0);

    assert(synth_note_hz(4, 9) == 440);
    assert(synth_note_hz(4, 0) == 262);
    assert(synth_note_hz(5, 0) == 523);
    assert(synth_note_hz(1, 0) == 33);
    assert(synth_note_hz(7, 24) == 8372);
    assert(synth_note_hz(3, 21) == 440);   // the same A, from a lower octave

    assert(synth_slider_ms(0) == 0);
    assert(synth_slider_ms(10) == 100);
    assert(synth_slider_ms(100) == 10000);
    assert(synth_slider_ms(-5) == 0 && synth_slider_ms(500) == 10000);
    printf("test_synth_keys: all passed\n");
    return 0;
}
