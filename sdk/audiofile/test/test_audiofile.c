// Host tests of the audio file reader (sdk/audiofile/): format sniffing and the
// pass-through to the WAV and MP3 readers (fixtures from sdk/mp3/test).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "audiofile.h"
#include "mod.h"
#include "mp3.h"
#include "wav.h"

#ifndef MOD_DIR
#define MOD_DIR "../sdk/mod/test"
#endif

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

static void test_passthrough(af_t *a, int channels);
static char modbuf[256];
static const char *modfix(const char *name) { snprintf(modbuf, sizeof modbuf, "%s/%s", MOD_DIR, name); return modbuf; }

static void test_sniff_mod(const char *name, int channels)
{
    af_info_t ai;
    mod_info_t mi;
    mod_t *m = mod_open(modfix(name), &mi);
    CHECK(m != NULL);
    mod_close(m);
    af_t *a = af_open(modfix(name), &ai);
    CHECK(a != NULL);
    if (!a) return;
    CHECK(ai.type == AF_MOD && ai.rate == 44100 && ai.channels == 2 && ai.exact);
    CHECK(ai.frames == mi.frames && ai.mod_channels == channels && ai.mod_channels == mi.mod_channels);
    CHECK(ai.src_bits == 0 && !ai.src_float && ai.src_channels == 0 && ai.kbps == 0);
    // Read and tell pass through; a MOD seek lands on the tick at or before the frame.
    int16_t buf[2 * 256];
    CHECK(af_tell(a) == 0 && af_read(a, buf, 256) == 256 && af_tell(a) == 256);
    CHECK(ai.frames > 20000 && af_seek(a, 20000) == 0);
    CHECK(af_tell(a) <= 20000 && af_tell(a) > 20000 - 1500);
    uint32_t t = af_tell(a);
    long n = af_read(a, buf, 100);
    CHECK(n == 100 && af_tell(a) == t + 100);
    // A second MOD is refused while this one is open, and fine after it is closed.
    af_info_t bi;
    CHECK(af_open(modfix(name), &bi) == NULL && errno == EBUSY);
    af_close(a);
    a = af_open(modfix(name), &bi);
    CHECK(a != NULL);
    af_close(a);
}

static void test_xm(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s/tone.xm", XM_DIR);
    af_info_t ai;
    af_t *a = af_open(path, &ai);
    CHECK(a != NULL);
    if (!a) return;
    CHECK(ai.type == AF_XM && ai.rate == 44100 && ai.channels == 2 && !ai.exact);
    CHECK(ai.mod_channels == 2 && ai.frames > 80000 && ai.frames < 90000);
    CHECK(ai.src_bits == 0 && !ai.src_float && ai.kbps == 0);
    int16_t buf[2 * 256];
    CHECK(af_tell(a) == 0 && af_read(a, buf, 256) == 256 && af_tell(a) == 256);
    CHECK(af_seek(a, 20000) == 0 && af_tell(a) == 20000);
    CHECK(af_read(a, buf, 100) == 100 && af_tell(a) == 20100);
    // Several XMs can be open: no EBUSY, unlike a MOD.
    af_t *b = af_open(path, NULL);
    CHECK(b != NULL);
    af_close(b);
    af_close(a);
    FILE *f = fopen(path, "rb");
    uint8_t mem[2048];
    size_t n = f ? fread(mem, 1, sizeof mem, f) : 0;
    if (f) fclose(f);
    a = af_open_mem(mem, n, &ai);
    CHECK(a && ai.type == AF_XM);
    af_close(a);
}

static void test_mod_misc(void)
{
    // A MOD named .wav opens as MOD: the extension is ignored.
    char tmpl[] = "/tmp/af_testXXXXXX.wav";
    int fd = mkstemps(tmpl, 4);
    FILE *f = fopen(modfix("tone.mod"), "rb");
    CHECK(fd >= 0 && f);
    if (fd >= 0 && f) {
        uint8_t buf[8192];
        size_t n = fread(buf, 1, sizeof buf, f);
        size_t total = 0;
        while (n) { CHECK(write(fd, buf, n) == (ssize_t)n); total += n; n = fread(buf, 1, sizeof buf, f); }
        close(fd);
        af_info_t ai;
        af_t *a = af_open(tmpl, &ai);
        CHECK(a && ai.type == AF_MOD);
        af_close(a);
        // 1083 bytes of it: not a MOD (and not anything else).
        CHECK(truncate(tmpl, 1083) == 0);
        CHECK(af_open(tmpl, &ai) == NULL && errno == EINVAL);
        (void)total;
    }
    if (f) fclose(f);
    if (fd >= 0) unlink(tmpl);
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
    test_sniff_mod("tone.mod", 4);
    test_sniff_mod("six.mod", 6);
    test_mod_misc();
    test_xm();
    test_errors();
    test_readwrite();
    if (failed) printf("%d failed\n", failed);
    else printf("test_audiofile: all passed\n");
    return failed != 0;
}
