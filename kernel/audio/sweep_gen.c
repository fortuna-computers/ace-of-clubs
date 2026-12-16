#include "sweep_gen.h"

#include <math.h>

#define RATE 44100

int32_t sweep_peak(int data_bits, int db)
{
    double full = ldexp(1.0, data_bits - 1) - 1;
    return (int32_t)(full * pow(10.0, db / 20.0));
}

void sweep_fill(void *out, size_t nframes, uint32_t first, int data_bits,
                int32_t peak, sweep_side_t side)
{
    for (size_t i = 0; i < nframes; i++) {
        // frame number modulo the rate keeps the phase exact for 1 kHz
        uint32_t k = (uint32_t)((first + i) % RATE);
        double s = sin(2 * 3.14159265358979323846 * SWEEP_HZ * k / RATE) * peak;
        int32_t v = (int32_t)lrint(s);
        int32_t l = side == SWEEP_RIGHT ? 0 : v;
        int32_t r = side == SWEEP_LEFT ? 0 : v;
        if (data_bits == 16) {
            ((int16_t *)out)[2 * i] = (int16_t)l;
            ((int16_t *)out)[2 * i + 1] = (int16_t)r;
        } else if (data_bits == 24) {
            // the ESP32-S3 DMA takes 24-bit samples packed in 3 bytes, low byte first
            uint8_t *q = (uint8_t *)out + 6 * i;
            for (int c = 0; c < 2; c++) {
                uint32_t x = (uint32_t)(c == 0 ? l : r);
                q[3 * c] = (uint8_t)x;
                q[3 * c + 1] = (uint8_t)(x >> 8);
                q[3 * c + 2] = (uint8_t)(x >> 16);
            }
        } else {
            ((int32_t *)out)[2 * i] = l;
            ((int32_t *)out)[2 * i + 1] = r;
        }
    }
}
