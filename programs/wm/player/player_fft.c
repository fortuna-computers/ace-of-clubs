// player's spectrum: see player_fft.h.
#include "player_fft.h"

// cos and sin of 2*pi*k/PL_FFT_N for k < PL_FFT_N/2, in Q15: round(32767 *
// cos(2*pi*k/256)). The upper half of the circle is these with signs.
static const int16_t tw_cos[PL_FFT_N / 2] = {
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580,
    31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683,
    27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731, 23170, 22594, 22005, 21403,
    20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179, 6393, 5602, 4808, 4011,
    3212, 2410, 1608, 804, 0, -804, -1608, -2410, -3212, -4011, -4808, -5602,
    -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793, -12539, -13279, -14010, -14732,
    -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510,
    -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971,
    -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
};
static const int16_t tw_sin[PL_FFT_N / 2] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739,
    9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811,
    25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
    32609, 32678, 32728, 32757, 32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
    32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268,
    28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151,
    15446, 14732, 14010, 13279, 12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179,
    6393, 5602, 4808, 4011, 3212, 2410, 1608, 804,
};

// The Hann window in Q15, from the cosine table: w(n) = (1 - cos(2*pi*n/N)) / 2.
static int32_t hann(int n)
{
    int32_t c = n < PL_FFT_N / 2 ? tw_cos[n] : -tw_cos[n - PL_FFT_N / 2];
    return (32768 - c) / 2;
}

void pl_fft(int16_t *re, int16_t *im)
{
    // Bit-reversal permutation.
    for (int i = 1, j = 0; i < PL_FFT_N; i++) {
        int bit = PL_FFT_N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            int16_t t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    // Butterflies with w = exp(-j*2*pi*k/len); each stage halves the values.
    for (int len = 2; len <= PL_FFT_N; len <<= 1) {
        int half = len / 2, step = PL_FFT_N / len;
        for (int i = 0; i < PL_FFT_N; i += len) {
            for (int k = 0; k < half; k++) {
                int32_t wr = tw_cos[k * step], wi = -tw_sin[k * step];
                int a = i + k, b = a + half;
                int32_t tr = (re[b] * wr - im[b] * wi + 16384) >> 15;
                int32_t ti = (re[b] * wi + im[b] * wr + 16384) >> 15;
                int32_t ur = re[a], ui = im[a];
                re[a] = (int16_t)((ur + tr) >> 1);
                im[a] = (int16_t)((ui + ti) >> 1);
                re[b] = (int16_t)((ur - tr) >> 1);
                im[b] = (int16_t)((ui - ti) >> 1);
            }
        }
    }
}

static uint32_t isqrt(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

// The first bin of each band; the last band ends at bin 127. Roughly
// logarithmic: bin k is k * 172 Hz at 44100 Hz.
static const uint8_t band_edge[PL_BARS + 1] = { 1, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 29, 38, 50, 66, 88, 128 };

// Bin magnitude of a full-scale sine after the Hann window and the 1/N
// scaling is 32767/4 = 8192; the table is 8000 * 10^(-(6-c)*10/20): 0 dB, -10
// ... -50 dB below a reference 2.4% under that, so rounding noise can't drop a
// full-scale sine to level 5. The entry c-1 is the threshold of level c.
static const uint16_t level_min[PL_CELLS] = { 25, 80, 253, 800, 2530, 8000 };

void pl_bars(const int16_t *mono, uint8_t bars[PL_BARS])
{
    int16_t re[PL_FFT_N], im[PL_FFT_N];
    int32_t sum = 0;
    for (int i = 0; i < PL_FFT_N; i++)
        sum += mono[i];
    int32_t mean = sum / PL_FFT_N;
    for (int i = 0; i < PL_FFT_N; i++) {
        int32_t v = mono[i] - mean;
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        re[i] = (int16_t)((v * hann(i)) >> 15);
        im[i] = 0;
    }
    pl_fft(re, im);
    for (int b = 0; b < PL_BARS; b++) {
        uint32_t peak = 0;
        for (int k = band_edge[b]; k < band_edge[b + 1]; k++) {
            uint32_t m = isqrt((uint32_t)(re[k] * re[k]) + (uint32_t)(im[k] * im[k]));
            if (m > peak)
                peak = m;
        }
        int level = 0;
        while (level < PL_CELLS && peak >= level_min[level])
            level++;
        bars[b] = (uint8_t)level;
    }
}
