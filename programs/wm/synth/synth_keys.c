#include "synth_keys.h"

#include <math.h>
#include <stddef.h>

// The layout is data: tracker style, the Z row is the lower octave, the Q row
// the upper one, the number rows hold the black keys.
static const struct { uint8_t hid; uint8_t note; } KEY_TABLE[] = {
    { 0x1D, 0 }, { 0x16, 1 }, { 0x1B, 2 }, { 0x07, 3 }, { 0x06, 4 }, { 0x19, 5 },
    { 0x0A, 6 }, { 0x05, 7 }, { 0x0B, 8 }, { 0x11, 9 }, { 0x0D, 10 }, { 0x10, 11 },
    { 0x14, 12 }, { 0x1F, 13 }, { 0x1A, 14 }, { 0x20, 15 }, { 0x08, 16 }, { 0x15, 17 },
    { 0x22, 18 }, { 0x17, 19 }, { 0x23, 20 }, { 0x1C, 21 }, { 0x24, 22 }, { 0x18, 23 },
    { 0x0C, 24 },
};

int synth_key_note(int hid)
{
    for (size_t i = 0; i < sizeof KEY_TABLE / sizeof KEY_TABLE[0]; i++)
        if (KEY_TABLE[i].hid == hid)
            return KEY_TABLE[i].note;
    return -1;
}

char synth_note_letter(int note)
{
    for (size_t i = 0; i < sizeof KEY_TABLE / sizeof KEY_TABLE[0]; i++) {
        if (KEY_TABLE[i].note != note)
            continue;
        int hid = KEY_TABLE[i].hid;   // USB HID: 0x04.. are A-Z, 0x1E.. are 1-9, then 0
        if (hid >= 0x04 && hid <= 0x1D)
            return (char)('A' + hid - 0x04);
        return hid == 0x27 ? '0' : (char)('1' + hid - 0x1E);
    }
    return 0;
}

uint32_t synth_note_hz(int octave, int note)
{
    int midi = 12 * (octave + 1) + note;
    return (uint32_t)(440.0 * pow(2.0, (midi - 69) / 12.0) + 0.5);   // lround is not in the ABI
}

int synth_slider_ms(int pos)
{
    pos = pos < 0 ? 0 : pos > 100 ? 100 : pos;
    return pos * pos;
}
