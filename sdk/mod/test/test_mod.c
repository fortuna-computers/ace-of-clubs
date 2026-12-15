// Host tests of the MOD reader (sdk/mod/): the fixtures in this folder are made
// by make_mod.py. Lengths are computed from the tick length, 44100*5/(2*tempo)
// frames, and a row of `speed` ticks.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mod.h"

#ifndef FIX_DIR
#define FIX_DIR "../sdk/mod/test"
#endif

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

// Reads everything in pieces of chunk frames into *all; returns the frames.
static long drain(mod_t *m, size_t chunk, int16_t **all, int *peak)
{
    int16_t *buf = malloc(chunk * 4);
    size_t cap = 1024, have = 0;
    int16_t *acc = malloc(cap * 2);
    long n;
    int pk = 0;
    while ((n = mod_read(m, buf, chunk)) > 0) {
        size_t add = (size_t)n * 2;
        if (have + add > cap) { cap = (have + add) * 2; acc = realloc(acc, cap * 2); }
        memcpy(acc + have, buf, add * 2);
        have += add;
        for (size_t i = 0; i < add; i++) { int v = abs(buf[i]); if (v > pk) pk = v; }
    }
    free(buf);
    if (peak) *peak = pk;
    if (all) *all = acc; else free(acc);
    return (long)(have / 2);
}

static uint32_t frames_of(const char *name, int *channels)
{
    mod_info_t in;
    mod_t *m = mod_open(fix(name), &in);
    CHECK(m != NULL);
    if (!m) return 0;
    if (channels) *channels = in.mod_channels;
    mod_close(m);
    return in.frames;
}

static void test_tone(void)
{
    mod_info_t in;
    mod_t *m = mod_open(fix("tone.mod"), &in);
    CHECK(m != NULL);
    if (!m) return;
    CHECK(in.rate == 44100 && in.channels == 2 && in.mod_channels == 4);
    CHECK(strcmp(in.title, "tone test") == 0);
    CHECK(in.frames == 16u * 6 * 882);
    int peak;
    CHECK(drain(m, 1001, NULL, &peak) == 84672);
    CHECK(peak > 0 && peak < 32767);
    CHECK(mod_read(m, (int16_t[2]){0}, 1) == 0);
    CHECK(mod_tell(m) == in.frames);
    mod_close(m);
}

static void test_lengths(void)
{
    int ch;
    CHECK(frames_of("speed.mod", NULL) == 8u * 3 * 882 + 8u * 3 * 735);
    CHECK(frames_of("jump.mod", NULL) == (64u + 8) * 6 * 882);
    CHECK(frames_of("six.mod", &ch) == 16u * 6 * 882 && ch == 6);
    CHECK(frames_of("trunc.mod", NULL) == frames_of("tone.mod", NULL));
}

static void test_mem_and_errors(void)
{
    size_t n;
    uint8_t *tone = slurp("tone.mod", &n);
    mod_info_t in;
    mod_t *m = mod_open_mem(tone, n, &in);
    CHECK(m != NULL && in.frames == 84672);
    // A second open while one is open.
    errno = 0;
    CHECK(mod_open(fix("tone.mod"), NULL) == NULL && errno == EBUSY);
    errno = 0;
    CHECK(mod_open_mem(tone, n, NULL) == NULL && errno == EBUSY);
    mod_close(m);
    m = mod_open_mem(tone, n, NULL);
    CHECK(m != NULL);
    mod_close(m);
    mod_close(NULL);

    size_t tn;
    uint8_t *trunc = slurp("trunc.mod", &tn);
    errno = 0;
    CHECK(mod_open_mem(trunc, tn, NULL) == NULL && errno == EINVAL);
    errno = 0;
    CHECK(mod_open_mem(tone, 100, NULL) == NULL && errno == EINVAL);

    uint8_t zeros[1084] = {0};
    errno = 0;
    CHECK(mod_open_mem(zeros, sizeof zeros, NULL) == NULL && errno == EINVAL);
    // A header claiming more than 4 MB of samples.
    uint8_t big[1084];
    memcpy(big, tone, sizeof big);
    for (int i = 1; i < 32; i++) big[i * 30 + 12] = big[i * 30 + 13] = 0xFF;
    big[952] = 127;                         // 128 patterns
    errno = 0;
    CHECK(mod_open_mem(big, sizeof big, NULL) == NULL && errno == EFBIG);
    free(tone);
    free(trunc);

    // Files: text, a short file, missing.
    char tmp[] = "/tmp/test_modXXXXXX";
    int fd = mkstemp(tmp);
    char text[2000];
    memset(text, 'x', sizeof text);
    CHECK(write(fd, text, sizeof text) == sizeof text);
    close(fd);
    errno = 0;
    CHECK(mod_open(tmp, NULL) == NULL && errno == EINVAL);
    unlink(tmp);
    errno = 0;
    CHECK(mod_open("/nonexistent/x.mod", NULL) == NULL && errno == ENOENT);
    CHECK(mod_open(fix("test_mod.c"), NULL) == NULL && errno == EINVAL);
    // Not hanging on a failed open: one can still open.
    m = mod_open(fix("tone.mod"), NULL);
    CHECK(m != NULL);
    mod_close(m);
}

// A header cut before the end of its patterns is not padded.
static void test_cut_pattern(void)
{
    size_t n;
    uint8_t *tone = slurp("tone.mod", &n);
    char tmp[] = "/tmp/test_modXXXXXX";
    int fd = mkstemp(tmp);
    CHECK(write(fd, tone, 1084 + 100) == 1084 + 100);
    close(fd);
    errno = 0;
    CHECK(mod_open(tmp, NULL) == NULL && errno == EINVAL);
    unlink(tmp);
    free(tone);
}

static void test_seek(void)
{
    mod_info_t in;
    mod_t *m = mod_open(fix("tone.mod"), &in);
    CHECK(m != NULL);
    if (!m) return;
    int16_t *whole;
    CHECK(drain(m, 777, &whole, NULL) == (long)in.frames);

    // To the middle: tick boundary at or before the target.
    uint32_t target = 40000;
    CHECK(mod_seek(m, target) == 0);
    uint32_t t = mod_tell(m);
    CHECK(t <= target && t + 882 > target && t % 882 == 0);
    // The audio from there matches the first pass, sample for sample.
    int16_t *rest;
    long n = drain(m, 500, &rest, NULL);
    CHECK(n == (long)(in.frames - t));
    CHECK(n > 0 && memcmp(rest, whole + 2 * (size_t)t, (size_t)n * 4) == 0);
    free(rest);

    // To the start and past the end.
    CHECK(mod_seek(m, 0) == 0 && mod_tell(m) == 0);
    n = drain(m, 4096, &rest, NULL);
    CHECK(n == (long)in.frames && memcmp(rest, whole, (size_t)n * 4) == 0);
    free(rest);
    CHECK(mod_seek(m, 0xFFFFFFFFu) == 0);
    CHECK(mod_tell(m) == in.frames);
    CHECK(mod_read(m, (int16_t[2]){0}, 1) == 0);
    free(whole);
    mod_close(m);
}

int main(void)
{
    test_tone();
    test_lengths();
    test_mem_and_errors();
    test_cut_pattern();
    test_seek();
    if (failed) { printf("test_mod: %d failed\n", failed); return 1; }
    printf("test_mod: all passed\n");
    return 0;
}
