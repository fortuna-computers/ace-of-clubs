// The CHIP-8 keypad on the PC keyboard. See chip8_keys.h.
#include "chip8_keys.h"

#define L(c) (0x04 + (c) - 'a')      // HID code of a letter
#define D(n) (0x1E + (n) - 1)        // HID code of the digit 1-9

// Indexed by the pad key.
static const uint8_t hid_of[16] = {
    L('x'), D(1), D(2), D(3),
    L('q'), L('w'), L('e'), L('a'),
    L('s'), L('d'), L('z'), L('c'),
    D(4), L('r'), L('f'), L('v'),
};

int ch8k_pad(uint8_t hid)
{
    for (int k = 0; k < 16; k++)
        if (hid_of[k] == hid)
            return k;
    return -1;
}
