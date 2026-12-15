// Host tests of the audio file reader (sdk/audiofile/): format sniffing and the
// pass-through to the WAV and MP3 readers (fixtures from sdk/mp3/test).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "audiofile.h"
#include "mp3.h"
#include "wav.h"

#ifndef FIX_DIR
#define FIX_DIR "../sdk/mp3/test"
#endif

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static char pathbuf[256];
static const char *fix(const char *name) { snprintf(pathbuf, sizeof pathbuf, "%s/%s", FIX_DIR, name); return pathbuf; }

static void le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

// A mono 16-bit 8000 Hz WAV of n frames (a ramp).
static uint8_t *make_wav(uint32_t n, size_t *len)
{
    *len = 44 + n * 2;
    uint8_t *b = calloc(1, *len);
    memcpy(b, "RIFF", 4); le32(b + 4, (uint32_t)*len - 8); memcpy(b + 8, "WAVEfmt ", 8);
    le32(b + 16, 16); b[20] = 1; b[22] = 1; le32(b + 24, 8000); le32(b + 28, 16000); b[32] = 2; b[34] = 16;
    memcpy(b + 36, "data", 4); le32(b + 40, n * 2);
    for (uint32_t i = 0; i < n; i++) { b[44 + 2 * i] = (uint8_t)i; b[45 + 2 * i] = (uint8_t)(i >> 8); }
    return b;
}

static void test_sniff_wav(void)
{
    size_t len;
    uint8_t *b = make_wav(1000, &len);
    af_info_t ai;
    wav_info_t wi;
    wav_t *w = wav_open_mem(b, len, &wi);
    af_t *a = af_open_mem(b, len, &ai);
    CHECK(a && w);
    CHECK(ai.type == AF_WAV && ai.exact && ai.kbps == 0);
    CHECK(ai.rate == wi.rate && ai.channels == wi.channels && ai.frames == wi.frames);
    CHECK(ai.src_bits == 16 && !ai.src_float && ai.src_channels == 1);
    af_close(a);
    wav_close(w);

    // A WAV named .mp3 opens as WAV: the extension is ignored.
    char tmpl[] = "/tmp/af_testXXXXXX.mp3";
    int fd = mkstemps(tmpl, 4);
    CHECK(fd >= 0);
    if (fd >= 0) {
        CHECK(write(fd, b, len) == (ssize_t)len);
        close(fd);
        a = af_open(tmpl, &ai);
        CHECK(a && ai.type == AF_WAV);
        af_close(a);
        unlink(tmpl);
    }
    free(b);
}

static void test_sniff_mp3(const char *name)
{
    af_info_t ai;
    mp3_info_t mi;
    mp3_t *m = mp3_open(fix(name), &mi);
    af_t *a = af_open(fix(name), &ai);
    CHECK(m && a);
    if (!m || !a) return;
    CHECK(ai.type == AF_MP3 && ai.src_bits == 0 && !ai.src_float);
    CHECK(ai.rate == mi.rate && ai.channels == mi.channels && ai.frames == mi.frames);
    CHECK(ai.exact == mi.exact && ai.kbps == mi.kbps && ai.src_channels == mi.channels);
    af_close(a);
    mp3_close(m);
}

static void test_errors(void)
{
    af_info_t ai;
    CHECK(af_open_mem("hello, world\n", 13, &ai) == NULL && errno == EINVAL);
    CHECK(af_open_mem("RIFF", 4, &ai) == NULL && errno == EINVAL);
    CHECK(af_open_mem("abcd", 4, &ai) == NULL && errno == EINVAL);
    CHECK(af_open_mem("", 0, &ai) == NULL && errno == EINVAL);
    CHECK(af_open_mem("RIFF\x04\0\0\0WAVX", 12, &ai) == NULL && errno == EINVAL);
    CHECK(af_open("/nonexistent/x.wav", &ai) == NULL && errno == ENOENT);
    char tmpl[] = "/tmp/af_testXXXXXX";
    int fd = mkstemp(tmpl);
    if (fd >= 0) {
        CHECK(write(fd, "just text\n", 10) == 10);
        close(fd);
        CHECK(af_open(tmpl, &ai) == NULL && errno == EINVAL);
        unlink(tmpl);
    }
    af_close(NULL);
}

static void test_passthrough(af_t *a, int channels)
{
    int16_t buf[2 * 256];
    CHECK(af_tell(a) == 0);
    long n = af_read(a, buf, 256);
    CHECK(n > 0);
    CHECK(af_tell(a) == (uint32_t)n);
    CHECK(af_seek(a, 500) == 0);
    CHECK(af_tell(a) == 500);
    n = af_read(a, buf, 100);
    CHECK(n > 0 && af_tell(a) == 500 + (uint32_t)n);
    (void)channels;
}

static void test_readwrite(void)
{
    size_t len;
    uint8_t *b = make_wav(2000, &len);
    af_info_t ai;
    af_t *a = af_open_mem(b, len, &ai);
    CHECK(a != NULL);
    if (a) {
        test_passthrough(a, ai.channels);
        int16_t s[1];
        CHECK(af_seek(a, 600) == 0 && af_read(a, s, 1) == 1 && s[0] == 600);
        af_close(a);
    }
    free(b);

    a = af_open(fix("cbr_stereo.mp3"), &ai);
    CHECK(a != NULL);
    if (a) {
        test_passthrough(a, ai.channels);
        af_close(a);
    }
}

int main(void)
{
    test_sniff_wav();
    test_sniff_mp3("cbr_info.mp3");
    test_sniff_mp3("id3.mp3");
    test_errors();
    test_readwrite();
    if (failed) printf("%d failed\n", failed);
    else printf("test_audiofile: all passed\n");
    return failed != 0;
}
