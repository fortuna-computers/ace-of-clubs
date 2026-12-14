// Host unit tests for the beep generator. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beep_gen.h"

#define N 256

static int32_t buf[2 * 16384];

static void test_length_and_shape(void)
{
    beep_gen_t g;
    beep_gen_init_table();
    beep_gen_init(&g);
    int32_t acc[2 * N] = {0};
    assert(!beep_gen_fill(&g, acc, N));          // idle: nothing added
    for (int i = 0; i < 2 * N; i++) assert(acc[i] == 0);

    beep_gen_start(&g);
    size_t blocks = 0;
    for (;;) {
        if (!beep_gen_fill(&g, buf + 2 * blocks * N, N))
            break;
        blocks++;
    }
    // 4410 frames in blocks of 256: 18 blocks (the last one partly filled).
    assert(blocks == (BEEP_FRAMES + N - 1) / N);
    assert(g.pos == BEEP_FRAMES);

    int32_t peak = 0;
    for (size_t i = 0; i < BEEP_FRAMES; i++) {
        assert(buf[2 * i] == buf[2 * i + 1]);                // L == R
        int32_t v = abs(buf[2 * i]);
        if (v > peak) peak = v;
        assert(v <= BEEP_AMP);
    }
    assert(peak > BEEP_AMP * 95 / 100);                      // reaches the full level
    assert(buf[0] == 0);                                     // starts at 0
    assert(abs(buf[2 * (BEEP_FRAMES - 1)]) <= 1);            // ends near 0
    // Frames past the end stay untouched (zero).
    for (size_t i = BEEP_FRAMES; i < blocks * N; i++) assert(buf[2 * i] == 0);
    // The fades: the first fade step is small, the steady part reaches the peak.
    int32_t head = 0, mid = 0;
    for (size_t i = 0; i < 20; i++) if (abs(buf[2 * i]) > head) head = abs(buf[2 * i]);
    for (size_t i = BEEP_FADE; i < BEEP_FADE + 40; i++) if (abs(buf[2 * i]) > mid) mid = abs(buf[2 * i]);
    assert(head < BEEP_AMP / 5);
    assert(mid > BEEP_AMP * 9 / 10);

    // The block after the end adds nothing.
    memset(acc, 0, sizeof acc);
    assert(!beep_gen_fill(&g, acc, N));
}

static void test_pitch(void)
{
    beep_gen_t g;
    beep_gen_init(&g);
    beep_gen_start(&g);
    size_t n = 0;
    while (beep_gen_fill(&g, buf + 2 * n, N)) n += N;
    // Rising zero crossings in the steady part (frames 220..4190, ~3970 frames).
    int crossings = 0;
    for (size_t i = BEEP_FADE + 1; i < BEEP_FRAMES - BEEP_FADE; i++)
        if (buf[2 * (i - 1)] < 0 && buf[2 * i] >= 0) crossings++;
    int expect = (int)((BEEP_FRAMES - 2 * BEEP_FADE) * (long)BEEP_HZ / 44100);   // ~79
    assert(abs(crossings - expect) <= 1);
}

static void test_restart(void)
{
    beep_gen_t g;
    beep_gen_init(&g);
    beep_gen_start(&g);
    size_t frames = 0;
    static int32_t acc[2 * N];
    // Play 2000 frames' worth (7 blocks = 1792, then restart), then run out.
    for (int b = 0; b < 8; b++) {
        memset(acc, 0, sizeof acc);
        assert(beep_gen_fill(&g, acc, N));
        frames += N;
    }
    assert(frames == 2048 && g.pos == 2048);
    beep_gen_start(&g);
    assert(g.pos == 0);
    size_t blocks = 0;
    while (beep_gen_fill(&g, buf + 2 * blocks * N, N)) blocks++;
    assert(blocks == (BEEP_FRAMES + N - 1) / N);
}

static void test_odd_blocks(void)
{
    beep_gen_t g;
    beep_gen_init(&g);
    beep_gen_start(&g);
    size_t total = 0;
    const size_t block = 1000;   // 4410 is not a multiple of it
    memset(buf, 0, sizeof buf);
    while (beep_gen_fill(&g, buf + 2 * total, block)) total += block;
    assert(total == 5000 && g.pos == BEEP_FRAMES);
    for (size_t i = BEEP_FRAMES; i < total; i++) assert(buf[2 * i] == 0);
}

int main(void)
{
    test_length_and_shape();
    test_pitch();
    test_restart();
    test_odd_blocks();
    printf("test_beep: all passed\n");
    return 0;
}
