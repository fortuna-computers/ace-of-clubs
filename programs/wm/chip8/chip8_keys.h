// The CHIP-8 keypad on the PC keyboard (task 14.27c): by position, so the 4x4 block
// 1 2 3 4 / Q W E R / A S D F / Z X C V is the pad 1 2 3 C / 4 5 6 D / 7 8 9 E / A 0 B F.
#ifndef CHIP8_KEYS_H
#define CHIP8_KEYS_H

#include <stdint.h>

int ch8k_pad(uint8_t hid);   // the pad key 0-15 for a USB HID code, or -1
#endif
