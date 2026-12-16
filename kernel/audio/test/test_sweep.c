// Host unit tests for the sweep generator. Run with `make test` in kernel/.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

#include "sweep_gen.h"

static int32_t maxabs16(const int16_t *p, size_t n)
{
    int32_t m = 0;
    for (size_t i = 0; i < n; i++)
        if (abs(p[i]) > m) m = abs(p[i]);
    return m;
}

static void test_peaks(void)
{
    assert(sweep_peak(16, 0) == 32767);
    assert(abs(sweep_peak(16, -6) - 16422) <= 2);        // half-ish: 10^(-6/20) = 0.501
    assert(sweep_peak(24, 0) == 8388607);
    assert(sweep_peak(32, 0) == 2147483647);
    assert(sweep_peak(16, -48) == 130);
}

static void test_16bit_both(void)
{
    static int16_t buf[2 * 441];
    sweep_fill(buf, 441, 0, 16, sweep_peak(16, 0), SWEEP_BOTH);
    assert(maxabs16(buf, 2 * 441) <= 32767 && maxabs16(buf, 2 * 441) > 32700);
    for (int i = 0; i < 441; i++) assert(buf[2 * i] == buf[2 * i + 1]);
    assert(buf[0] == 0);
}

static void test_one_side(void)
{
    static int16_t buf[2 * 441];
    sweep_fill(buf, 441, 0, 16, 1000, SWEEP_LEFT);
    for (int i = 0; i < 441; i++) assert(buf[2 * i + 1] == 0);
    assert(maxabs16(buf, 2 * 441) <= 1000 && maxabs16(buf, 2 * 441) > 995);
    sweep_fill(buf, 441, 0, 16, 1000, SWEEP_RIGHT);
    for (int i = 0; i < 441; i++) assert(buf[2 * i] == 0);
    assert(maxabs16(buf, 2 * 441) <= 1000 && maxabs16(buf, 2 * 441) > 995);
}

static void test_24bit_packed(void)
{
    static uint8_t buf[6 * 441];
    sweep_fill(buf, 441, 0, 24, sweep_peak(24, 0), SWEEP_LEFT);
    int32_t m = 0;
    for (int i = 0; i < 441; i++) {
        int32_t l = (int32_t)(buf[6 * i] | buf[6 * i + 1] << 8 | (int8_t)buf[6 * i + 2] << 16);
        assert(buf[6 * i + 3] == 0 && buf[6 * i + 4] == 0 && buf[6 * i + 5] == 0);   // right slot silent
        if (abs(l) > m) m = abs(l);
    }
    assert(m <= 8388607 && m > 8388607 * 0.999);   // 44.1 samples a cycle: the crest falls between samples
}

static void test_32bit(void)
{
    static int32_t buf[2 * 441];
    sweep_fill(buf, 441, 0, 32, sweep_peak(32, -6), SWEEP_BOTH);
    int64_t m = 0;
    for (int i = 0; i < 2 * 441; i++)
        if (llabs(buf[i]) > m) m = llabs(buf[i]);
    assert(m <= sweep_peak(32, -6) && m > sweep_peak(32, -6) * 0.999);
}

static void test_blocks_join(void)
{
    static int16_t a[2 * 200], b[2 * 100], c[2 * 100];
    sweep_fill(a, 200, 0, 16, 20000, SWEEP_BOTH);
    sweep_fill(b, 100, 0, 16, 20000, SWEEP_BOTH);
    sweep_fill(c, 100, 100, 16, 20000, SWEEP_BOTH);
    for (int i = 0; i < 200; i++) assert(a[2 * i] == (i < 100 ? b[2 * i] : c[2 * (i - 100)]));
}

int main(void)
{
    test_peaks();
    test_16bit_both();
    test_one_side();
    test_24bit_packed();
    test_32bit();
    test_blocks_join();
    puts("test_sweep: ok");
    return 0;
}
