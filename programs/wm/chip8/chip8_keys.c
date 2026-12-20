// The CHIP-8 keypad on the PC keyboard. See chip8_keys.h.
#include "chip8_keys.h"

#include <stdio.h>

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

char ch8k_pc_char(int pad)
{
    if (pad < 0 || pad > 15)
        return '?';
    uint8_t h = hid_of[pad];
    return h >= 0x1E && h <= 0x26 ? (char)('1' + h - 0x1E) : (char)('A' + h - 0x04);
}

// The pad as the real one is laid out: 1 2 3 C / 4 5 6 D / 7 8 9 E / A 0 B F.
static const char pad_rows[4][4] = { { 1, 2, 3, 12 }, { 4, 5, 6, 13 }, { 7, 8, 9, 14 }, { 10, 0, 11, 15 } };

int ch8k_help_row(int row, char *out, int size)
{
    if (row < 0 || row > 3 || size <= 0) {
        if (size > 0)
            out[0] = '\0';
        return 0;
    }
    int n = snprintf(out, (size_t)size, "%X=%c   %X=%c   %X=%c   %X=%c",
                     pad_rows[row][0], ch8k_pc_char(pad_rows[row][0]),
                     pad_rows[row][1], ch8k_pc_char(pad_rows[row][1]),
                     pad_rows[row][2], ch8k_pc_char(pad_rows[row][2]),
                     pad_rows[row][3], ch8k_pc_char(pad_rows[row][3]));
    return n < 0 ? 0 : n;
}
