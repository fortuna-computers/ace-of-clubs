// The CHIP-8 keypad on the PC keyboard (task 14.27c): by position, so the 4x4 block
// 1 2 3 4 / Q W E R / A S D F / Z X C V is the pad 1 2 3 C / 4 5 6 D / 7 8 9 E / A 0 B F.
#ifndef CHIP8_KEYS_H
#define CHIP8_KEYS_H

#include <stdint.h>

int ch8k_pad(uint8_t hid);   // the pad key 0-15 for a USB HID code, or -1
char ch8k_pc_char(int pad);  // the PC key (upper case letter or digit) that is pad key 0-15, '?' if out of range
// Row 0-3 of the help grid, "1:1  2:2  3:3  C:4" style: the pad key, a colon, the PC key, for the
// four pad keys of that row. Returns the length written (0 when row is out of range).
int ch8k_help_row(int row, char *out, int size);
#endif
