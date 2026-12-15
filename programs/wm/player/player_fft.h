// player's spectrum (11.10c2): a 256-point integer FFT and the 16 bar levels
// drawn from it. Pure C, no float, no system calls: tested on the host.
#ifndef PLAYER_FFT_H
#define PLAYER_FFT_H

#include <stdint.h>

#define PL_FFT_N 256
#define PL_BARS 16
#define PL_CELLS 6          // a bar's level is 0..PL_CELLS

// In place, radix-2, Q15 fixed point, scaled by 1/2 per stage (so the
// result is the true transform divided by PL_FFT_N). re and im hold
// PL_FFT_N values each.
void pl_fft(int16_t *re, int16_t *im);

// 16 bar levels 0..6 from PL_FFT_N mono samples: the mean is removed, a Hann
// window applied, then the FFT; bins 1..127 fall in 16 log-spaced bands
// and each band's loudest bin, in dB below a full-scale sine, gives the
// level (10 dB per cell, floor -60 dB: a full-scale sine is 6, a sine
// 50 dB down is 1, quieter is 0).
void pl_bars(const int16_t *mono, uint8_t bars[PL_BARS]);

#endif
