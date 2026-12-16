// The sample generator behind kshell `audio sweep` (16.39a): a 1 kHz sine at a
// chosen level, in 16-, 24- or 32-bit frames. Pure C, host-tested by
// audio/test/test_sweep.c.
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef enum { SWEEP_BOTH, SWEEP_LEFT, SWEEP_RIGHT } sweep_side_t;

#define SWEEP_HZ 1000

// Peak of the sine at `db` dBFS (0 or below) for `data_bits` data (16, 24 or
// 32): the full scale 2^(data_bits-1)-1 times 10^(db/20).
int32_t sweep_peak(int data_bits, int db);

// Write nframes stereo frames of the sine, starting at frame number `first`
// (so blocks join without a click), into out. Frames are 2 * data_bits/8
// bytes, as the ESP32-S3 I2S DMA takes them: int16 samples for 16 bits, 3
// packed bytes (low byte first) for 24, int32 samples for 32. The slot not
// selected by `side` is zero.
void sweep_fill(void *out, size_t nframes, uint32_t first, int data_bits,
                int32_t peak, sweep_side_t side);
