#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "player_fft.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void sine(int16_t *x, int bin, double amp)
{
    for (int n = 0; n < PL_FFT_N; n++)
        x[n] = (int16_t)lrint(amp * sin(2 * M_PI * bin * n / PL_FFT_N));
}

static int band_of(int bin)
{
    static const int edge[17] = { 1, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 29, 38, 50, 66, 88, 128 };
    for (int b = 0; b < 16; b++)
        if (bin >= edge[b] && bin < edge[b + 1])
            return b;
    return -1;
}

static void test_fft(void)
{
    int16_t re[PL_FFT_N] = { 0 }, im[PL_FFT_N] = { 0 };
    re[0] = 16384;                          // an impulse: flat, 16384 / 256 everywhere
    pl_fft(re, im);
    int flat = 1;
    for (int k = 0; k < PL_FFT_N; k++)
        if (re[k] < 63 || re[k] > 65 || im[k] < -1 || im[k] > 1)
            flat = 0;
    CHECK(flat);

    sine(re, 20, 16384);                    // a sine of amplitude A: two bins of A/2
    memset(im, 0, sizeof im);
    pl_fft(re, im);
    int peak_ok = 1;
    for (int k = 0; k < PL_FFT_N; k++) {
        int mag = abs(re[k]) + abs(im[k]);
        if ((k == 20 || k == PL_FFT_N - 20) ? (mag < 8150 || mag > 8230) : mag > 3)
            peak_ok = 0;
    }
    CHECK(peak_ok);
}

static void test_bars(void)
{
    int16_t x[PL_FFT_N] = { 0 };
    uint8_t bars[PL_BARS];

    pl_bars(x, bars);                       // silence
    int zero = 1;
    for (int b = 0; b < PL_BARS; b++)
        zero &= bars[b] == 0;
    CHECK(zero);

    for (int n = 0; n < PL_FFT_N; n++)      // DC: bin 0 is left out, the mean is removed
        x[n] = 20000;
    pl_bars(x, bars);
    zero = 1;
    for (int b = 0; b < PL_BARS; b++)
        zero &= bars[b] == 0;
    CHECK(zero);

    static const int bins[3] = { 1, 10, 100 };
    for (int i = 0; i < 3; i++) {
        sine(x, bins[i], 32767);
        pl_bars(x, bars);
        int want = band_of(bins[i]), highest = 1;
        for (int b = 0; b < PL_BARS; b++)
            if (b != want && bars[b] >= bars[want])
                highest = 0;
        CHECK(bars[want] == 6 && highest);
    }
    sine(x, 10, 32767.0 / 316);             // 50 dB down: one cell
    pl_bars(x, bars);
    CHECK(bars[band_of(10)] == 1);
    sine(x, 10, 32767.0 / 1000);            // 60 dB down: nothing
    pl_bars(x, bars);
    CHECK(bars[band_of(10)] == 0);
}

int main(void)
{
    test_fft();
    test_bars();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
