// Host unit tests for the synthesizer core. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "synth_core.h"

#define N 256

static synth_core_t c;

static void fresh(void)
{
    synth_core_init_table();
    synth_core_init(&c);
}

// Run `frames` frames through fill; keeps the last frame's left sample in *last.
static int32_t run(size_t frames, int32_t *peak)
{
    static int32_t acc[2 * N];
    int32_t last = 0;
    while (frames) {
        size_t n = frames < N ? frames : N;
        memset(acc, 0, sizeof acc);
        synth_core_fill(&c, acc, n);
        for (size_t i = 0; i < n; i++) {
            last = acc[2 * i];
            if (peak && abs(last) > *peak) *peak = abs(last);
        }
        frames -= n;
    }
    return last;
}

static const synth_adsr_t hold = { 0, 0, 0, 100 };   // jump on, held, jump off

static void test_handles_and_allocation(void)
{
    fresh();
    int h[16];
    for (int i = 0; i < 16; i++) {
        h[i] = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50);
        assert(h[i] >= 16);
        for (int j = 0; j < i; j++) assert(h[i] != h[j]);
    }
    assert(synth_core_busy(&c) == 16);
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50) == -EBUSY);
    int hi = synth_core_play(&c, 1, SYNTH_HIGH, SYNTH_SQUARE, &hold, 440, 50);
    assert(hi >= 16 && synth_core_busy(&c) == 16);
    assert(synth_core_release(&c, 1, h[0]) == -ESTALE);   // the oldest LOW was stolen
    assert(synth_core_release(&c, 1, h[1]) == 0);
}

static void test_steal_order(void)
{
    fresh();
    int h[16];
    for (int i = 0; i < 16; i++)
        h[i] = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50);
    synth_core_release(&c, 1, h[5]);   // newer than h[0..4], but releasing
    synth_core_play(&c, 1, SYNTH_HIGH, SYNTH_SQUARE, &hold, 440, 50);
    assert(synth_core_set(&c, 1, h[5], 440, 10) == -ESTALE);   // the releasing one went
    assert(synth_core_set(&c, 1, h[0], 440, 10) == 0);         // older held one stays

    fresh();
    int hh[16];
    for (int i = 0; i < 16; i++)
        hh[i] = synth_core_play(&c, 1, SYNTH_HIGH, SYNTH_SQUARE, &hold, 440, 50);
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50) == -EBUSY);
    int n = synth_core_play(&c, 1, SYNTH_HIGH, SYNTH_SQUARE, &hold, 440, 50);
    assert(n >= 16);
    assert(synth_core_set(&c, 1, hh[0], 440, 10) == -ESTALE);   // the oldest HIGH
    assert(synth_core_set(&c, 1, hh[1], 440, 10) == 0);
}

static void test_owner_and_handles(void)
{
    fresh();
    int h = synth_core_play(&c, 7, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50);
    assert(synth_core_set(&c, 8, h, 440, 50) == -EPERM);
    assert(synth_core_release(&c, 8, h) == -EPERM);
    assert(synth_core_set(&c, 7, 3, 440, 50) == -EINVAL);
    assert(synth_core_release(&c, 7, -1) == -EINVAL);
    assert(synth_core_release(&c, 7, h) == 0);
    assert(synth_core_release(&c, 7, h) == -ESTALE);          // twice
    assert(synth_core_set(&c, 7, h, 500, 20) == 0);           // set works in the release
    assert(synth_core_set(&c, 7, h, 19, 20) == -EINVAL);
}

static void test_sustain_zero_frees(void)
{
    fresh();
    synth_adsr_t e = { 10, 20, 0, 0 };
    int h = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 100);
    run(441 + 882 - 10, NULL);
    assert(synth_core_busy(&c) == 1);
    run(40, NULL);
    assert(synth_core_busy(&c) == 0);
    assert(synth_core_release(&c, 1, h) == -ESTALE);
    int32_t acc[2 * N] = {0};
    assert(!synth_core_fill(&c, acc, N));
}

static void test_envelope(void)
{
    fresh();
    synth_adsr_t e = { 10, 0, 10, 100 };
    synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 441, 100);
    int32_t peak = 0;
    run(441, &peak);
    run(441, &peak);   // the square's full level, a whole second period passes
    assert(peak >= 7900 && peak <= 8000);
    // Release: a held note, then 10 ms to silence.
    fresh();
    int h = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 441, 100);
    run(2000, NULL);
    assert(synth_core_release(&c, 1, h) == 0);
    run(441, NULL);
    assert(synth_core_busy(&c) == 0);
    int32_t acc[2 * N] = {0};
    synth_core_fill(&c, acc, N);
    for (int i = 0; i < 2 * N; i++) assert(acc[i] == 0);
}

static void test_release_owner(void)
{
    fresh();
    synth_adsr_t e = { 0, 0, 10, 100 };
    int a = synth_core_play(&c, 7, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 50);
    int b = synth_core_play(&c, 8, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 50);
    synth_core_release_owner(&c, 7);
    assert(synth_core_busy(&c) == 2);          // the release time still runs
    run(500, NULL);
    assert(synth_core_busy(&c) == 1);
    assert(synth_core_set(&c, 7, a, 440, 50) == -ESTALE);
    assert(synth_core_set(&c, 8, b, 440, 50) == 0);
}

static void test_waves(void)
{
    fresh();
    synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SINE, &hold, 441, 100);
    static int32_t acc[2 * 44100];
    for (int i = 0; i < 44100; i += N) {
        size_t n = 44100 - i < N ? 44100 - i : N;
        synth_core_fill(&c, acc + 2 * i, n);
    }
    int crossings = 0;
    for (int i = 1; i < 44100; i++)
        if ((acc[2 * (i - 1)] < 0) != (acc[2 * i] < 0)) crossings++;
    assert(abs(crossings - 882) <= 2);   // 441 periods, 2 crossings each

    fresh();
    synth_core_play(&c, 1, SYNTH_LOW, SYNTH_NOISE, &hold, 20000, 100);
    memset(acc, 0, sizeof acc);
    synth_core_fill(&c, acc, N);
    synth_core_fill(&c, acc + 2 * N, N);
    int differ = 0;
    for (int i = 1; i < 2 * N; i++) {
        assert(abs(acc[2 * i]) <= 8000);
        if (acc[2 * i] != acc[2 * (i - 1)]) differ++;
    }
    assert(differ > 100);
}

static void test_argument_checks(void)
{
    fresh();
    synth_adsr_t e = { 0, 0, 0, 100 };
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 19, 50) == -EINVAL);
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 20001, 50) == -EINVAL);
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 101) == -EINVAL);
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, -1) == -EINVAL);
    assert(synth_core_play(&c, 1, SYNTH_LOW, 4, &e, 440, 50) == -EINVAL);
    assert(synth_core_play(&c, 1, 2, SYNTH_SQUARE, &e, 440, 50) == -EINVAL);
    e.attack_ms = 10001;
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 50) == -EINVAL);
    e.attack_ms = 0; e.sustain = 101;
    assert(synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 50) == -EINVAL);
    assert(synth_core_busy(&c) == 0);
    // NULL: the default envelope, attack 5 ms (220 frames).
    synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, NULL, 441, 100);
    int32_t peak = 0;
    run(64, &peak);
    assert(peak < 8000 / 2);
    run(400, &peak);
    assert(peak >= 7900);
}

static void test_generation_wrap(void)
{
    fresh();
    for (int i = 0; i < SYNTH_CHANNELS; i++) c.ch[i].gen = SYNTH_GEN_MAX;
    int h = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &hold, 440, 50);
    assert(h > 0 && (h >> 4) == 1);
    assert(synth_core_release(&c, 1, h) == 0);
}

static void test_steal_fade(void)
{
    fresh();
    int h[16];
    synth_adsr_t e = { 5, 0, 50, 100 };
    for (int i = 0; i < 16; i++)
        h[i] = synth_core_play(&c, 1, SYNTH_LOW, SYNTH_SQUARE, &e, 440, 100);
    // Only the oldest note (channel 0) is traced: silence the others via level 0.
    for (int i = 1; i < 16; i++) synth_core_set(&c, 1, h[i], 440, 0);
    run(1000, NULL);
    int32_t before = run(1, NULL);
    // The next frame of the old voice would be ~8000 or -8000; steal and compare.
    int hi = synth_core_play(&c, 1, SYNTH_HIGH, SYNTH_SQUARE, &e, 440, 100);
    assert(hi >= 16);
    int32_t first = run(1, NULL);
    assert(abs(first - before) <= SYNTH_AMP / SYNTH_FADE + 8000 / 220 + 2);
}

int main(void)
{
    test_handles_and_allocation();
    test_steal_order();
    test_owner_and_handles();
    test_sustain_zero_frees();
    test_envelope();
    test_release_owner();
    test_waves();
    test_argument_checks();
    test_generation_wrap();
    test_steal_fade();
    puts("test_synth: all passed");
    return 0;
}
