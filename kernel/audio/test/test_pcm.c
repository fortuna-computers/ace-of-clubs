// Host unit tests for the PCM converter and ring. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pcm_conv.h"
#include "pcm_ring.h"

#define MAXOUT 100000

static int16_t out[2 * MAXOUT];

// Convert all of in (len bytes) in pieces of `chunk` bytes; returns frames.
static size_t convert(pcm_conv_t *c, const uint8_t *in, size_t len, size_t chunk, int16_t *dst)
{
    size_t frames = 0;
    for (size_t pos = 0; pos < len; pos += chunk) {
        size_t n = len - pos < chunk ? len - pos : chunk, used;
        frames += pcm_conv_run(c, in + pos, n, &used, dst + 2 * frames, MAXOUT - frames);
        assert(used == n);
    }
    return frames;
}

static void test_identity(void)
{
    uint8_t in[4000];
    for (int i = 0; i < 1000; i++) {
        int16_t l = (int16_t)(i * 37 - 20000), r = (int16_t)(15000 - i * 31);
        in[4 * i] = l & 255; in[4 * i + 1] = (uint8_t)(l >> 8);
        in[4 * i + 2] = r & 255; in[4 * i + 3] = (uint8_t)(r >> 8);
    }
    pcm_conv_t c;
    assert(pcm_conv_init(&c, 44100, 16, 2));
    assert(convert(&c, in, sizeof in, sizeof in, out) == 1000);
    assert(memcmp(out, in, sizeof in) == 0);
}

static void test_mono_and_8bit(void)
{
    pcm_conv_t c;
    uint8_t m16[6] = { 0x34, 0x12, 0xff, 0xff, 0x00, 0x80 };   // 0x1234, -1, -32768
    assert(pcm_conv_init(&c, 44100, 16, 1));
    assert(convert(&c, m16, 6, 6, out) == 3);
    assert(out[0] == 0x1234 && out[1] == 0x1234 && out[2] == -1 && out[3] == -1);
    assert(out[4] == -32768 && out[5] == -32768);

    uint8_t m8[3] = { 0, 128, 255 };
    assert(pcm_conv_init(&c, 44100, 8, 1));
    assert(convert(&c, m8, 3, 3, out) == 3);
    assert(out[0] == -32768 && out[2] == 0 && out[4] == 32512);
}

static void test_rates(void)
{
    static uint8_t in[48000];
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)i;
    pcm_conv_t c;
    // 22050: twice the frames, midpoints are averages.
    assert(pcm_conv_init(&c, 22050, 8, 1));
    size_t n = convert(&c, in, 100, 100, out);
    assert(n == 200);
    assert(out[0] == (int16_t)((0 - 128) * 256 / 2));          // ramp from silence
    assert(out[2] == (0 - 128) * 256);                         // frame 0
    assert(out[4] == ((0 - 128) * 256 + (1 - 128) * 256) / 2); // midpoint of 0 and 1
    assert(out[6] == (1 - 128) * 256);
    // Counts per second of input.
    static const struct { uint32_t rate; size_t want; } cases[] = {
        { 48000, 44100 }, { 8000, 44100 }, { 11025, 44100 }, { 22050, 44100 }, { 32000, 44100 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        static uint8_t sec[48000 * 2];
        assert(pcm_conv_init(&c, cases[i].rate, 8, 1));
        n = convert(&c, sec, cases[i].rate, cases[i].rate, out);
        assert(n + 3 >= cases[i].want && n <= cases[i].want + 3);   // the first frame starts one step in
    }
}

static void test_chunking(void)
{
    static uint8_t in[3000];
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)(i * 7 + (i >> 3));
    static int16_t ref[2 * MAXOUT], got[2 * MAXOUT];
    static const uint32_t rates[] = { 8000, 22050, 44100, 48000 };
    static const size_t chunks[] = { 1, 3, 1000 };
    for (int bits = 8; bits <= 16; bits += 8)
        for (int ch = 1; ch <= 2; ch++)
            for (size_t r = 0; r < 4; r++) {
                pcm_conv_t c;
                assert(pcm_conv_init(&c, rates[r], bits, ch));
                size_t fsz = (size_t)(bits / 8 * ch), len = sizeof in / fsz * fsz;
                size_t nref = convert(&c, in, len, len, ref);
                for (int k = 0; k < 3; k++) {
                    assert(pcm_conv_init(&c, rates[r], bits, ch));
                    size_t n = convert(&c, in, len, chunks[k], got);
                    assert(n == nref && memcmp(ref, got, 4 * n) == 0);
                }
            }
}

static void test_out_max(void)
{
    static uint8_t in[400];
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)(i * 5);
    static int16_t ref[2 * MAXOUT], got[2 * MAXOUT];
    pcm_conv_t c;
    assert(pcm_conv_init(&c, 11025, 8, 1));
    size_t nref = convert(&c, in, sizeof in, sizeof in, ref);

    assert(pcm_conv_init(&c, 11025, 8, 1));
    size_t pos = 0, made = 0;
    while (pos < sizeof in) {   // 5 output frames at a time: 4 per input frame, so 1 input frame a call
        size_t used;
        size_t n = pcm_conv_run(&c, in + pos, sizeof in - pos, &used, got + 2 * made, 5);
        assert(n <= 5 && used > 0);
        made += n;
        pos += used;
    }
    assert(made == nref && memcmp(ref, got, 4 * made) == 0);

    // Too small for even one input frame: nothing consumed.
    assert(pcm_conv_init(&c, 11025, 8, 1));
    size_t used = 99;
    assert(pcm_conv_run(&c, in, 10, &used, got, 3) == 0 && used == 0);
}

static void test_bad_args(void)
{
    pcm_conv_t c;
    assert(!pcm_conv_init(&c, 7999, 16, 2));
    assert(!pcm_conv_init(&c, 48001, 16, 2));
    assert(!pcm_conv_init(&c, 44100, 12, 2));
    assert(!pcm_conv_init(&c, 44100, 16, 0));
    assert(!pcm_conv_init(&c, 44100, 16, 3));
    assert(pcm_conv_init(&c, 8000, 8, 1) && pcm_conv_init(&c, 48000, 16, 2));
}

static void test_ring(void)
{
    int16_t buf[2 * 8], src[2 * 8], dst[2 * 8];
    pcm_ring_t r;
    assert(!pcm_ring_init(&r, buf, 6));
    assert(pcm_ring_init(&r, buf, 8));
    for (int i = 0; i < 8; i++) { src[2 * i] = (int16_t)i; src[2 * i + 1] = (int16_t)-i; }
    assert(pcm_ring_space(&r) == 8 && pcm_ring_queued(&r) == 0);
    assert(pcm_ring_push(&r, src, 8) == 8);
    assert(pcm_ring_space(&r) == 0);
    assert(pcm_ring_push(&r, src, 1) == 0);

    int32_t acc[2 * 8];
    for (int i = 0; i < 16; i++) acc[i] = 1000;
    assert(pcm_ring_pop_add(&r, acc, 3) == 3);
    assert(acc[0] == 1000 && acc[2] == 1001 && acc[5] == 998 && acc[6] == 1000);
    assert(pcm_ring_space(&r) == 3);

    // Wrap around: push 3 more, order must hold.
    assert(pcm_ring_push(&r, src + 2 * 5, 3) == 3);
    memset(acc, 0, sizeof acc);
    assert(pcm_ring_pop_add(&r, acc, 8) == 8);   // asks for more than queued (8 here: 5 + 3)
    int want[8] = { 3, 4, 5, 6, 7, 5, 6, 7 };
    for (int i = 0; i < 8; i++) assert(acc[2 * i] == want[i] && acc[2 * i + 1] == -want[i]);

    // Pop past empty adds only what was there.
    for (int i = 0; i < 16; i++) acc[i] = 5;
    assert(pcm_ring_push(&r, src, 2) == 2);
    assert(pcm_ring_pop_add(&r, acc, 8) == 2);
    assert(acc[4] == 5 && acc[2] == 6);
    (void)dst;
}

int main(void)
{
    test_identity();
    test_mono_and_8bit();
    test_rates();
    test_chunking();
    test_out_max();
    test_bad_args();
    test_ring();
    puts("test_pcm: all passed");
    return 0;
}
