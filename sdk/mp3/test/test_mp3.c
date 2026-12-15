// Host tests of the MP3 reader (sdk/mp3/): the fixtures in this folder are made
// by make_fixtures.sh. They check structure and our wrapper, not bit-exact audio.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mp3.h"

#ifndef FIX_DIR
#define FIX_DIR "../sdk/mp3/test"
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

// Reads everything in chunks of chunk frames; returns the frames, *peak the max |sample|.
static long drain(mp3_t *m, int channels, size_t chunk, int16_t **all, int *peak)
{
    int16_t *buf = malloc(chunk * (size_t)channels * 2);
    size_t cap = 0, have = 0;
    int16_t *acc = NULL;
    long n;
    int pk = 0;
    while ((n = mp3_read(m, buf, chunk)) > 0) {
        size_t add = (size_t)n * (size_t)channels;
        if (have + add > cap) { cap = (have + add) * 2; acc = realloc(acc, cap * 2); }
        memcpy(acc + have, buf, add * 2);
        have += add;
        for (size_t i = 0; i < add; i++) { int v = abs(buf[i]); if (v > pk) pk = v; }
    }
    free(buf);
    if (n < 0) return -1;
    if (peak) *peak = pk;
    if (all) *all = acc; else free(acc);
    return (long)(have / (size_t)channels);
}

static void test_cbr_info(void)
{
    mp3_info_t i;
    mp3_t *m = mp3_open(fix("cbr_info.mp3"), &i);
    CHECK(m != NULL);
    if (!m) return;
    CHECK(i.rate == 44100 && i.channels == 2 && i.exact && !i.vbr);
    CHECK(i.kbps >= 126 && i.kbps <= 130);
    CHECK(i.frames % 1152 == 0 && i.frames > 0);
    int peak;
    long n = drain(m, 2, 1000, NULL, &peak);
    CHECK(n == (long)i.frames);        // the Info frame is not delivered
    CHECK(peak > 8000);
    CHECK(mp3_tell(m) == i.frames);
    mp3_close(m);
}

static void test_cbr_estimate(void)
{
    mp3_info_t i;
    mp3_t *m = mp3_open(fix("cbr_stereo.mp3"), &i);
    CHECK(m != NULL);
    if (!m) return;
    CHECK(!i.exact && !i.vbr && i.channels == 2 && i.kbps == 128);
    long n = drain(m, 2, 1152, NULL, NULL);
    CHECK(n > 0 && labs(n - (long)i.frames) <= 2304);
    mp3_close(m);
}

static void test_vbr_and_mpeg2(void)
{
    mp3_info_t i;
    mp3_t *m = mp3_open(fix("vbr_xing.mp3"), &i);
    CHECK(m != NULL);
    if (m) {
        CHECK(i.vbr && i.exact && i.channels == 1 && i.rate == 44100);
        CHECK(drain(m, 1, 500, NULL, NULL) == (long)i.frames);
        mp3_close(m);
    }
    m = mp3_open(fix("mpeg2.mp3"), &i);
    CHECK(m != NULL);
    if (m) {
        CHECK(i.rate == 22050 && i.channels == 1 && i.frames % 576 == 0 && i.frames > 0);
        CHECK(drain(m, 1, 576, NULL, NULL) == (long)i.frames);
        mp3_close(m);
    }
}

static void test_id3(void)
{
    mp3_info_t a, b;
    mp3_t *x = mp3_open(fix("cbr_info.mp3"), &a);
    mp3_t *y = mp3_open(fix("id3.mp3"), &b);
    CHECK(x && y);
    if (x && y) {
        CHECK(a.frames == b.frames && a.rate == b.rate && a.channels == b.channels);
        CHECK(drain(y, 2, 1152, NULL, NULL) == (long)b.frames);
    }
    mp3_close(x);
    mp3_close(y);
    // the ID3v1 tag is really there: 128 bytes ending in "TAG" at -128
    size_t n;
    uint8_t *d = slurp("id3.mp3", &n);
    CHECK(d && n > 128 && !memcmp(d + n - 128, "TAG", 3) && !memcmp(d, "ID3", 3));
    free(d);
}

static void test_chunks_and_mem(void)
{
    const char *names[] = { "cbr_info.mp3", "cbr_stereo.mp3", "vbr_xing.mp3", "mpeg2.mp3", "id3.mp3" };
    for (unsigned k = 0; k < sizeof names / sizeof *names; k++) {
        mp3_info_t i, j;
        mp3_t *m = mp3_open(fix(names[k]), &i);
        size_t len;
        uint8_t *d = slurp(names[k], &len);
        mp3_t *mm = mp3_open_mem(d, len, &j);
        CHECK(m && mm);
        if (m && mm) {
            CHECK(!memcmp(&i, &j, sizeof i));
            int16_t *big = NULL, *odd = NULL, *mem = NULL;
            long nb = drain(m, i.channels, 100000, &big, NULL);
            mp3_seek(m, 0);
            long no = drain(m, i.channels, 7, &odd, NULL);
            long nm = drain(mm, i.channels, 1, &mem, NULL);
            CHECK(nb > 0 && nb == no && nb == nm);
            CHECK(nb > 0 && !memcmp(big, odd, (size_t)nb * i.channels * 2));
            CHECK(nb > 0 && !memcmp(big, mem, (size_t)nb * i.channels * 2));
            free(big); free(odd); free(mem);
        }
        mp3_close(m);
        mp3_close(mm);
        free(d);
    }
}

static int all_zero(const int16_t *p, size_t n) { while (n--) if (*p++) return 0; return 1; }

static void test_seek(const char *name)
{
    mp3_info_t i;
    mp3_t *m = mp3_open(fix(name), &i);
    CHECK(m != NULL);
    if (!m) return;
    int16_t first[1152 * 2], again[1152 * 2], buf[1152 * 2];
    CHECK(mp3_read(m, first, 1152) == 1152);
    CHECK(mp3_seek(m, 0) == 0 && mp3_tell(m) == 0);
    CHECK(mp3_read(m, again, 1152) == 1152);
    CHECK(!memcmp(first, again, (size_t)1152 * i.channels * 2));

    uint32_t mid = i.frames / 2;
    CHECK(mp3_seek(m, mid) == 0 && mp3_tell(m) == mid);
    CHECK(mp3_read(m, buf, 1152) == 1152);
    CHECK(!all_zero(buf, (size_t)1152 * i.channels));
    CHECK(mp3_tell(m) == mid + 1152);
    // the rest after a seek is about what is left
    long rest = drain(m, i.channels, 1000, NULL, NULL);
    CHECK(labs(rest - (long)(i.frames - mid - 1152)) <= 3 * 1152);

    CHECK(mp3_seek(m, i.frames + 5000) == 0 && mp3_tell(m) == i.frames);
    CHECK(mp3_read(m, buf, 1152) == 0);
    CHECK(mp3_seek(m, 100) == 0 && mp3_read(m, buf, 10) == 10);   // back from the end
    mp3_close(m);
}

static void test_errors(void)
{
    mp3_info_t i;
    uint8_t zeros[65536 + 1024] = {0};
    uint8_t wav[64] = "RIFF\x24\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\x44\xac\0\0\x88\x58\x01\0\x02\0\x10\0data";
    const char *txt = "hello, this is not an mp3 file at all\n";

    errno = 0; CHECK(mp3_open_mem(wav, sizeof wav, &i) == NULL && errno == EINVAL);
    errno = 0; CHECK(mp3_open_mem(txt, strlen(txt), &i) == NULL && errno == EINVAL);
    errno = 0; CHECK(mp3_open_mem(zeros, sizeof zeros, &i) == NULL && errno == EINVAL);
    errno = 0; CHECK(mp3_open_mem(zeros, 0, &i) == NULL && errno == EINVAL);
    errno = 0; CHECK(mp3_open("/nonexistent/x.mp3", &i) == NULL && errno == ENOENT);

    // cut in the middle of a frame: the whole frames play, no error
    size_t len;
    uint8_t *d = slurp("cbr_info.mp3", &len);
    mp3_t *m = mp3_open_mem(d, len - 100, &i);
    CHECK(m != NULL);
    if (m) {
        long n = drain(m, 2, 1152, NULL, NULL);
        CHECK(n > 0 && n < (long)i.frames && n >= (long)i.frames - 3 * 1152);
        CHECK(mp3_read(m, (int16_t[2304]){0}, 1152) == 0);
        mp3_close(m);
    }
    free(d);
    mp3_close(NULL);
}

int main(void)
{
    test_cbr_info();
    test_cbr_estimate();
    test_vbr_and_mpeg2();
    test_id3();
    test_chunks_and_mem();
    test_seek("cbr_stereo.mp3");   // proportional path
    test_seek("vbr_xing.mp3");     // TOC path
    test_seek("cbr_info.mp3");
    test_errors();
    if (failed) { printf("%d failed\n", failed); return 1; }
    printf("all passed\n");
    return 0;
}
