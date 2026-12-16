// Host tests of the XM reader (sdk/xm/): the fixtures in this folder are made
// by make_xm.py. Lengths are computed from the tick length, 44100*5/(2*bpm)
// frames (882 at 125 bpm), and a row of `speed` (6) ticks.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "xmfile.h"

#ifndef FIX_DIR
#define FIX_DIR "../sdk/xm/test"
#endif

#define ROW 5292u   // 6 ticks of 882 frames

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static char pathbuf[256];
static const char *fix(const char *name) { snprintf(pathbuf, sizeof pathbuf, "%s/%s", FIX_DIR, name); return pathbuf; }

static uint8_t *slurp(const char *name, size_t *n)
{
    FILE *f = fopen(fix(name), "rb");
    if (!f) { printf("FAIL: cannot read %s\n", pathbuf); failed++; *n = 0; return NULL; }
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    rewind(f);
    uint8_t *b = malloc(*n + 1);
    if (fread(b, 1, *n, f) != *n) failed++;
    fclose(f);
    return b;
}

// Reads everything in pieces of chunk frames into *all (malloc'd); returns the frames.
static long drain(xmf_t *x, size_t chunk, int16_t **all)
{
    int16_t *buf = malloc(chunk * 4);
    size_t cap = 1024, have = 0;
    int16_t *acc = malloc(cap * 2);
    long n;
    while ((n = xmf_read(x, buf, chunk)) > 0) {
        size_t add = (size_t)n * 2;
        if (have + add > cap) { cap = (have + add) * 2; acc = realloc(acc, cap * 2); }
        memcpy(acc + have, buf, add * 2);
        have += add;
    }
    free(buf);
    if (all) *all = acc; else free(acc);
    return (long)(have / 2);
}

static long energy(const int16_t *p, size_t frames)
{
    long long e = 0;
    for (size_t i = 0; i < 2 * frames; i++) e += (long long)p[i] * p[i] / 1024;
    return (long)e;
}

static void test_tone(void)
{
    xmf_info_t in;
    xmf_t *x = xmf_open(fix("tone.xm"), &in);
    CHECK(x != NULL);
    if (!x) return;
    CHECK(in.rate == XMF_RATE && in.channels == 2 && in.xm_channels == 2);
    CHECK(strcmp(in.title, "tone test") == 0);
    // 16 rows; the length comes from a scan at 1 kHz: within 2 ms.
    CHECK(in.frames + 100 >= 16 * ROW && in.frames <= 16 * ROW + 100);
    int16_t *all;
    long n = drain(x, 1000, &all);
    CHECK(n == (long)in.frames);
    CHECK(xmf_tell(x) == in.frames);
    CHECK(energy(all, (size_t)n) > 1000);   // the tone sounds
    CHECK(xmf_read(x, all, 10) == 0);       // at the end it stays at the end
    free(all);
    xmf_close(x);
}

static void test_jump(void)
{
    xmf_info_t in;
    xmf_t *x = xmf_open(fix("jump.xm"), &in);
    CHECK(x != NULL);
    if (!x) return;
    // 8 rows of pattern 0, then 4 of pattern 1 up to its jump back to order 0.
    CHECK(in.frames + 100 >= 12 * ROW && in.frames <= 12 * ROW + 100);
    xmf_close(x);
}

static void test_sniff_and_errors(void)
{
    size_t n;
    uint8_t *tone = slurp("tone.xm", &n);
    CHECK(xmf_sniff(tone, n) == 1);
    CHECK(xmf_sniff(tone, XMF_HEADER_BYTES - 1) == 0);   // short
    CHECK(xmf_sniff("RIFF....WAVEfmt  garbage garbage garbage garbage garbage garbage", 62) == 0);
    uint8_t mod[1084] = { 0 };
    memcpy(mod + 1080, "M.K.", 4);
    CHECK(xmf_sniff(mod, sizeof mod) == 0);
    uint8_t bad[64];
    memcpy(bad, tone, sizeof bad);
    bad[58] = 3;                                          // version 1.03: libxm does not play it
    CHECK(xmf_sniff(bad, sizeof bad) == 0);

    xmf_t *x = xmf_open_mem(tone, n, NULL);               // info NULL is fine
    CHECK(x != NULL);
    xmf_close(x);
    xmf_close(NULL);

    CHECK(xmf_open_mem(mod, sizeof mod, NULL) == NULL && errno == EINVAL);
    CHECK(xmf_open_mem("hello", 5, NULL) == NULL && errno == EINVAL);
    CHECK(xmf_open_mem(tone, XMF_MAX_BYTES + 1, NULL) == NULL && errno == EFBIG);
    // libxm reads a file cut short as if the rest were zeros: the module opens,
    // with silent sample data or empty rows. It must not crash or read past the buffer.
    uint8_t *cut = malloc(n);   // exact size, so a tool like valgrind sees an overrun
    for (size_t len = XMF_HEADER_BYTES; len < n; len += 37) {
        memcpy(cut, tone, len);
        xmf_t *c = xmf_open_mem(cut, len, NULL);
        CHECK((c != NULL) == (len >= 336));   // a cut header is refused (BPM 0 would divide by zero)
        if (c) drain(c, 4096, NULL);
        xmf_close(c);
    }
    free(cut);
    xmf_t *t = xmf_open(fix("trunc.xm"), &(xmf_info_t){ 0 });
    CHECK(t != NULL);   // the last 40 bytes of the sample are missing
    xmf_close(t);
    CHECK(xmf_open("/nonexistent/x.xm", NULL) == NULL && errno == ENOENT);
    free(tone);
}

static void test_seek(void)
{
    xmf_info_t in;
    xmf_t *x = xmf_open(fix("tone.xm"), &in);
    CHECK(x != NULL);
    if (!x) return;
    int16_t *whole;
    CHECK(drain(x, 1000, &whole) == (long)in.frames);

    // Seek to the middle: the audio from there has the energy of the same
    // stretch of the first pass (a seek is within ~1 ms, so not byte for byte).
    uint32_t t = in.frames / 2;
    CHECK(xmf_seek(x, t) == 0 && xmf_tell(x) == t);
    int16_t *rest;
    long n = drain(x, 500, &rest);
    CHECK(n == (long)(in.frames - t));
    long e1 = energy(rest, (size_t)n), e0 = energy(whole + 2 * (size_t)t, (size_t)n);
    CHECK(e0 > 0 && e1 > e0 * 9 / 10 && e1 < e0 * 11 / 10);
    free(rest);

    // To the start: the same song again, and past the end.
    CHECK(xmf_seek(x, 0) == 0 && xmf_tell(x) == 0);
    n = drain(x, 4096, &rest);
    CHECK(n == (long)in.frames && memcmp(rest, whole, (size_t)n * 4) == 0);
    free(rest);
    CHECK(xmf_seek(x, 0xFFFFFFFFu) == 0);
    CHECK(xmf_tell(x) == in.frames);
    CHECK(xmf_read(x, (int16_t[2]){0}, 1) == 0);
    free(whole);
    xmf_close(x);
}

// Two XMs open at once, read alternately, give what each gives alone.
static void test_two_open(void)
{
    xmf_info_t ia, ib;
    xmf_t *a = xmf_open(fix("tone.xm"), &ia), *b = xmf_open(fix("jump.xm"), &ib);
    CHECK(a && b);
    if (!a || !b) return;
    int16_t pa[400], pb[400], *wa, *wb;
    xmf_t *a2 = xmf_open(fix("tone.xm"), NULL), *b2 = xmf_open(fix("jump.xm"), NULL);
    drain(a2, 1000, &wa);
    drain(b2, 1000, &wb);
    for (int i = 0; i < 5; i++) {
        CHECK(xmf_read(a, pa, 200) == 200);
        CHECK(xmf_read(b, pb, 200) == 200);
        CHECK(memcmp(pa, wa + 400 * i, 800) == 0);
        CHECK(memcmp(pb, wb + 400 * i, 800) == 0);
    }
    free(wa);
    free(wb);
    xmf_close(a);
    xmf_close(b);
    xmf_close(a2);
    xmf_close(b2);
}

int main(void)
{
    test_tone();
    test_jump();
    test_sniff_and_errors();
    test_seek();
    test_two_open();
    if (failed) { printf("test_xmfile: %d failed\n", failed); return 1; }
    printf("test_xmfile: all passed\n");
    return 0;
}
