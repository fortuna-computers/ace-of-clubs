// The CHIP-8, SUPER-CHIP and XO-CHIP interpreter (task 14.27b): pure C, no I/O.
// The front end (14.27c) feeds it keys, calls ch8_frame at 60 Hz and draws `screen`.
#ifndef CHIP8_CPU_H
#define CHIP8_CPU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { CH8_CHIP8, CH8_SCHIP, CH8_XOCHIP };

// Quirk bits (Timendus's names).
enum {
    CH8_Q_VFRESET = 1,   // 8XY1/2/3 set VF to 0
    CH8_Q_MEMORY  = 2,   // FX55/FX65 leave I = I + X + 1
    CH8_Q_VBLANK  = 4,   // DXYN ends the frame's instructions (display wait)
    CH8_Q_CLIP    = 8,   // sprites clip at the edges (else wrap)
    CH8_Q_SHIFT   = 16,  // 8XY6/8XYE shift VX in place (else VY into VX)
    CH8_Q_JUMP    = 32,  // BNNN is BXNN: jump to XNN + VX (else NNN + V0)
};

#define CH8_W 128
#define CH8_H 64

typedef struct {
    uint8_t mem[65536];            // 4 KB used outside xochip
    uint8_t v[16], dt, st, sp, plane, pitch;
    uint16_t pc, i, stack[16];
    uint8_t screen[CH8_H][CH8_W];  // per pixel: bit 0 plane 1, bit 1 plane 2
    bool hires, halted, waiting;   // waiting: FX0A
    uint8_t wait_reg, pattern[16], flags[16];
    uint16_t keys, keys_prev;      // bit k = key k held; keys_prev: held since FX0A began (FX0A ends when one is released)
    int mode;
    unsigned quirks;
    uint32_t rng;
    char error[64];                // why halted ("" after 00FD), e.g. "bad opcode 0x5AB1 at 0x2F4"
} ch8;

unsigned ch8_quirks_for(int mode);                    // the mode's default quirk set
void ch8_init(ch8 *c, int mode, unsigned quirks, uint32_t seed);
int  ch8_load(ch8 *c, const uint8_t *rom, size_t n);  // 0, or -1 (EFBIG) past memory
void ch8_set_keys(ch8 *c, uint16_t keys);
void ch8_frame(ch8 *c, int ipf);                      // up to ipf steps, then the timers -1
int  ch8_step(ch8 *c);                                // one instruction; 1 = the frame must end
int  ch8_width(const ch8 *c);                         // pixels across the store the front end shows

#endif
