// Host tests of the WAV reader (sdk/wav/): WAVs are built in memory.
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "wav.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

typedef struct { uint8_t *p; size_t n; } blob;

static void put(blob *b, const void *d, size_t n) { b->p = realloc(b->p, b->n + n); memcpy(b->p + b->n, d, n); b->n += n; }
static void put16(blob *b, unsigned v) { uint8_t x[2] = { v, v >> 8 }; put(b, x, 2); }
static void put32(blob *b, uint32_t v) { put16(b, v & 0xFFFF); put16(b, v >> 16); }

typedef struct { unsigned tag, ch, rate, bits, align; int ext; } fmt_t;

static void put_fmt(blob *b, fmt_t f)
{
    put(b, "fmt ", 4);
    put32(b, f.ext ? 40 : 16);
    put16(b, f.ext ? 0xFFFE : f.tag);
    put16(b, f.ch); put32(b, f.rate); put32(b, f.rate * f.align); put16(b, f.align); put16(b, f.bits);
    if (f.ext) {
        put16(b, 22); put16(b, f.bits); put32(b, 3);
        put16(b, f.tag);
        put(b, "\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 14);
    }
}

static fmt_t pcm(unsigned ch, unsigned bits, unsigned rate)
{
    return (fmt_t){ 1, ch, rate, bits, ch * (bits / 8), 0 };
}

// RIFF + fmt + data (size field dsize) + the payload + tail.
static blob make(fmt_t f, const void *data, size_t n, uint32_t dsize, const char *tail, size_t tn)
{
    blob b = { 0 };
    put(&b, "RIFF", 4); put32(&b, 0); put(&b, "WAVE", 4);
    put_fmt(&b, f);
    put(&b, "data", 4); put32(&b, dsize); put(&b, data, n);
    if (tn) put(&b, tail, tn);
    return b;
}

static int16_t *read_all(wav_t *w, size_t ch, long *got, size_t step)
{
    int16_t *out = malloc(1 << 20);
    long total = 0;
    for (;;) {
        long r = wav_read(w, out + total * ch, step);
        if (r <= 0) break;
        total += r;
    }
    *got = total;
    return out;
}

static void test_pcm16(void)
{
    int16_t in[2000];
    for (int i = 0; i < 2000; i++) in[i] = (int16_t)(i * 37 - 30000);
    blob b = make(pcm(2, 16, 44100), in, sizeof in, sizeof in, NULL, 0);
    wav_info_t info;
    wav_t *w = wav_open_mem(b.p, b.n, &info);
    CHECK(w);
    CHECK(info.rate == 44100 && info.channels == 2 && info.frames == 1000 && info.src_bits == 16 &&
          !info.src_float && info.src_channels == 2);
    size_t steps[] = { 1000, 1, 7 };
    for (int s = 0; s < 3; s++) {
        wav_seek(w, 0);
        long got;
        int16_t *o = read_all(w, 2, &got, steps[s]);
        CHECK(got == 1000 && !memcmp(o, in, sizeof in));
        free(o);
    }
    CHECK(wav_read(w, in, 10) == 0);
    wav_close(w);
    free(b.p);
}

static void check1(fmt_t f, const void *data, size_t n, int16_t want)
{
    blob b = make(f, data, n, n, NULL, 0);
    wav_t *w = wav_open_mem(b.p, b.n, NULL);
    int16_t o = 0;
    CHECK(w && wav_read(w, &o, 1) == 1 && o == want);
    if (o != want) printf("  got %d want %d\n", o, want);
    wav_close(w);
    free(b.p);
}

static void test_formats(void)
{
    uint8_t u8[3] = { 0, 128, 255 };
    blob b = make(pcm(1, 8, 8000), u8, 3, 3, NULL, 0);
    wav_t *w = wav_open_mem(b.p, b.n, NULL);
    int16_t o[3];
    CHECK(w && wav_read(w, o, 3) == 3 && o[0] == -32768 && o[1] == 0 && o[2] == 32512);
    wav_close(w); free(b.p);

    check1(pcm(1, 24, 22050), "\xff\xff\x7f", 3, 32767);
    check1(pcm(1, 24, 22050), "\x00\x00\x80", 3, -32768);
    check1(pcm(1, 24, 22050), "\x00\x01\x00", 3, 1);
    check1(pcm(1, 32, 48000), "\x00\x00\x34\x12", 4, 0x1234);

    float fl[] = { 1.0f, -1.0f, 2.0f, 0.5f, NAN };
    int16_t want[] = { 32767, -32767, 32767, 16383, 0 };
    fmt_t ff = { 3, 1, 44100, 32, 4, 0 };
    blob bf = make(ff, fl, sizeof fl, sizeof fl, NULL, 0);
    int16_t of[5];
    w = wav_open_mem(bf.p, bf.n, NULL);
    CHECK(w && wav_read(w, of, 5) == 5 && !memcmp(of, want, sizeof want));
    wav_close(w); free(bf.p);

    // A block larger than the read buffer would loop forever in wav_read.
    {
        fmt_t big = pcm(1100, 32, 44100);
        uint8_t zero[8] = { 0 };
        blob bb = make(big, zero, 8, 8, NULL, 0);
        w = wav_open_mem(bb.p, bb.n, NULL);
        CHECK(w == NULL && errno == ENOTSUP);
        free(bb.p);
    }

    // extensible, PCM 16 and float
    int16_t s16[2] = { 1234, -5 };
    fmt_t e1 = { 1, 2, 44100, 16, 4, 1 };
    blob be = make(e1, s16, 4, 4, NULL, 0);
    wav_info_t info;
    w = wav_open_mem(be.p, be.n, &info);
    int16_t oe[2];
    CHECK(w && info.frames == 1 && wav_read(w, oe, 1) == 1 && oe[0] == 1234 && oe[1] == -5);
    wav_close(w); free(be.p);
    fmt_t e2 = { 3, 1, 44100, 32, 4, 1 };
    float one = 1.0f;
    be = make(e2, &one, 4, 4, NULL, 0);
    w = wav_open_mem(be.p, be.n, &info);
    CHECK(w && info.src_float && wav_read(w, oe, 1) == 1 && oe[0] == 32767);
    wav_close(w); free(be.p);
}

static void test_channels(void)
{
    int16_t in[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
    blob b = make(pcm(6, 16, 44100), in, sizeof in, sizeof in, NULL, 0);
    wav_info_t info;
    wav_t *w = wav_open_mem(b.p, b.n, &info);
    CHECK(w && info.channels == 2 && info.src_channels == 6 && info.frames == 2);
    int16_t o[4] = { 0 };
    CHECK(wav_read(w, o, 4) == 2 && o[0] == 1 && o[1] == 2 && o[2] == 7 && o[3] == 8);
    wav_close(w); free(b.p);
}

static void test_chunks(void)
{
    // unknown chunk before fmt, odd-sized chunk (padded), LIST after data
    blob b = { 0 };
    put(&b, "RIFF", 4); put32(&b, 0); put(&b, "WAVE", 4);
    put(&b, "junk", 4); put32(&b, 3); put(&b, "abc\0", 4);
    put_fmt(&b, pcm(1, 16, 8000));
    put(&b, "odd ", 4); put32(&b, 1); put(&b, "x\0", 2);
    int16_t d[3] = { 7, 8, 9 };
    put(&b, "data", 4); put32(&b, 6); put(&b, d, 6);
    put(&b, "LIST", 4); put32(&b, 4); put(&b, "INFO", 4);
    wav_info_t info;
    wav_t *w = wav_open_mem(b.p, b.n, &info);
    int16_t o[4];
    CHECK(w && info.frames == 3 && wav_read(w, o, 4) == 3 && o[0] == 7 && o[2] == 9);
    wav_close(w); free(b.p);
}

static void test_data_size(void)
{
    int16_t d[5] = { 1, 2, 3, 4, 5 };
    uint32_t sizes[] = { 0xFFFFFFFFu, 0, 1000 };
    for (int i = 0; i < 3; i++) {
        blob b = make(pcm(2, 16, 44100), d, sizeof d, sizes[i], NULL, 0);   // 2.5 frames: one partial
        wav_info_t info;
        wav_t *w = wav_open_mem(b.p, b.n, &info);
        CHECK(w && info.frames == 2);
        wav_close(w); free(b.p);
    }
    blob b = make(pcm(1, 16, 8000), d, sizeof d, 4, NULL, 0);   // size smaller than the file
    wav_info_t info;
    wav_t *w = wav_open_mem(b.p, b.n, &info);
    CHECK(w && info.frames == 2);
    wav_close(w); free(b.p);
}

static void expect_err(const void *p, size_t n, int err, int line)
{
    errno = 0;
    wav_t *w = wav_open_mem(p, n, NULL);
    if (w || errno != err) { printf("FAIL %s:%d: want errno %d, got %p errno %d\n", __FILE__, line, err, (void *)w, errno); failed++; }
    wav_close(w);
}
#define EXPECT(b, e) expect_err((b).p, (b).n, e, __LINE__)

static void test_errors(void)
{
    uint8_t z[8] = { 0 };
    blob b = make(pcm(1, 16, 8000), z, 8, 8, NULL, 0);
    wav_t *ok = wav_open_mem(b.p, b.n, NULL);
    CHECK(ok); wav_close(ok);

    blob c = { 0 };
    put(&c, "RIFX", 4); put32(&c, 0); put(&c, "WAVE", 4); EXPECT(c, EINVAL);
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "AVI ", 4); EXPECT(c, EINVAL);
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "WAVE", 4);
    put(&c, "data", 4); put32(&c, 0); EXPECT(c, EINVAL);          // data, no fmt
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "WAVE", 4); EXPECT(c, EINVAL);   // nothing
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "WAVE", 4);
    put_fmt(&c, pcm(1, 16, 8000)); EXPECT(c, EINVAL);             // no data
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "WAVE", 4);
    put(&c, "data", 4); put32(&c, 0); put_fmt(&c, pcm(1, 16, 8000)); EXPECT(c, EINVAL);  // data first
    c.n = 0; put(&c, "RIFF", 4); put32(&c, 0); put(&c, "WAVE", 4);
    put(&c, "fmt ", 4); put32(&c, 14); put(&c, z, 14); put(&c, "data", 4); put32(&c, 0); EXPECT(c, EINVAL);
    free(c.p);
    free(b.p);

    fmt_t f = pcm(0, 16, 8000); f.align = 0;
    b = make(f, z, 8, 8, NULL, 0); EXPECT(b, EINVAL); free(b.p);
    f = pcm(2, 16, 8000); f.align = 3;
    b = make(f, z, 8, 8, NULL, 0); EXPECT(b, EINVAL); free(b.p);

    f = pcm(1, 16, 8000); f.tag = 2;
    b = make(f, z, 8, 8, NULL, 0); EXPECT(b, ENOTSUP); free(b.p);
    f = pcm(1, 12, 8000); f.align = 2;
    b = make(f, z, 8, 8, NULL, 0); EXPECT(b, ENOTSUP); free(b.p);
    f = (fmt_t){ 3, 1, 8000, 64, 8, 0 };
    b = make(f, z, 8, 8, NULL, 0); EXPECT(b, ENOTSUP); free(b.p);
    b = make(pcm(1, 16, 7999), z, 8, 8, NULL, 0); EXPECT(b, ENOTSUP); free(b.p);
    b = make(pcm(1, 16, 48001), z, 8, 8, NULL, 0); EXPECT(b, ENOTSUP); free(b.p);
    b = make(pcm(1, 16, 48000), z, 8, 8, NULL, 0);
    ok = wav_open_mem(b.p, b.n, NULL); CHECK(ok); wav_close(ok); free(b.p);

    errno = 0;
    CHECK(!wav_open("/nonexistent/x.wav", NULL) && errno == ENOENT);
    wav_close(NULL);
}

static void test_seek(void)
{
    int16_t d[100];
    for (int i = 0; i < 100; i++) d[i] = (int16_t)i;
    blob b = make(pcm(1, 16, 8000), d, sizeof d, sizeof d, NULL, 0);
    wav_t *w = wav_open_mem(b.p, b.n, NULL);
    int16_t o[10];
    CHECK(wav_tell(w) == 0);
    CHECK(wav_read(w, o, 10) == 10 && wav_tell(w) == 10 && o[9] == 9);
    CHECK(wav_seek(w, 50) == 0 && wav_tell(w) == 50 && wav_read(w, o, 1) == 1 && o[0] == 50);
    CHECK(wav_seek(w, 0) == 0 && wav_read(w, o, 1) == 1 && o[0] == 0);
    CHECK(wav_seek(w, 5000) == 0 && wav_tell(w) == 100 && wav_read(w, o, 1) == 0);
    wav_close(w); free(b.p);
}

static void test_file(void)
{
    enum { N = 6000 };      // frames; 24000 bytes, several 4 KB refills
    int16_t *d = malloc(N * 4);
    for (int i = 0; i < N * 2; i++) d[i] = (int16_t)(i * 13);
    blob b = make(pcm(2, 16, 44100), d, N * 4, N * 4, NULL, 0);
    char path[] = "/tmp/test_wav_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0 && write(fd, b.p, b.n) == (ssize_t)b.n);
    close(fd);
    wav_info_t info;
    wav_t *w = wav_open(path, &info);
    CHECK(w && info.frames == N);
    long got;
    int16_t *o = read_all(w, 2, &got, 777);
    CHECK(got == N && !memcmp(o, d, N * 4));
    free(o);
    CHECK(wav_seek(w, 1500) == 0);
    int16_t two[4];
    CHECK(wav_read(w, two, 2) == 2 && !memcmp(two, d + 3000, 8));
    CHECK(wav_seek(w, 0) == 0);
    o = read_all(w, 2, &got, 5000);
    CHECK(got == N && !memcmp(o, d, N * 4));
    free(o);
    wav_close(w);

    // a file cut short in the middle of the data: reads what is there
    CHECK(truncate(path, 44 + 4000 * 4 + 2) == 0);
    w = wav_open(path, &info);
    CHECK(w && info.frames == 4000);
    o = read_all(w, 2, &got, 1000);
    CHECK(got == 4000 && !memcmp(o, d, 4000 * 4));
    free(o);
    wav_close(w);
    unlink(path);
    free(d); free(b.p);
}

int main(void)
{
    test_pcm16();
    test_formats();
    test_channels();
    test_chunks();
    test_data_size();
    test_errors();
    test_seek();
    test_file();
    if (failed) { printf("%d FAILED\n", failed); return 1; }
    printf("test_wav: ok\n");
    return 0;
}
