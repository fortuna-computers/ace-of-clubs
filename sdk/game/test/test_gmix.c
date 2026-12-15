// Host tests of the game library's mixer (game_mix.c, task 9.17h3).
#include <stdio.h>
#include <string.h>

#include "game_mix.h"

static int checks, failures;
#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

static int32_t acc[64 * 2];

static void test_mono_same(void)
{
    int16_t s[4] = { 100, -200, 300, -400 };
    gmix_voice v;
    gmix_voice_start(&v, s, 4, 1, 44100, 100);
    memset(acc, 0, sizeof acc);
    CHECK(!gmix_voice_add(&v, acc, 8));     // ends inside the block
    for (int i = 0; i < 4; i++)
        CHECK(acc[2 * i] == s[i] && acc[2 * i + 1] == s[i]);
    for (int i = 4; i < 8; i++)
        CHECK(acc[2 * i] == 0 && acc[2 * i + 1] == 0);
}

static void test_level(void)
{
    int16_t s[2] = { 1000, -1000 };
    gmix_voice v;
    gmix_voice_start(&v, s, 2, 1, 44100, 50);
    memset(acc, 0, sizeof acc);
    gmix_voice_add(&v, acc, 2);
    CHECK(acc[0] == 500 && acc[2] == -500);
    gmix_voice_start(&v, s, 2, 1, 44100, 0);
    memset(acc, 0, sizeof acc);
    gmix_voice_add(&v, acc, 2);
    CHECK(acc[0] == 0);
}

static void test_stereo(void)
{
    int16_t s[4] = { 10, 20, 30, 40 };      // L R L R
    gmix_voice v;
    gmix_voice_start(&v, s, 2, 2, 44100, 100);
    memset(acc, 0, sizeof acc);
    gmix_voice_add(&v, acc, 2);
    CHECK(acc[0] == 10 && acc[1] == 20 && acc[2] == 30 && acc[3] == 40);
}

static void test_half_rate(void)
{
    int16_t s[3] = { 0, 100, 200 };
    gmix_voice v;
    gmix_voice_start(&v, s, 3, 1, 22050, 100);
    memset(acc, 0, sizeof acc);
    gmix_voice_add(&v, acc, 6);
    CHECK(acc[0] == 0 && acc[2] == 50 && acc[4] == 100 && acc[6] == 150 && acc[8] == 200);
    CHECK(acc[10] == 200 && acc[12] == 0);  // the last frame holds; ended after 6 frames = 3 * 2
}

static void test_high_rate_shrinks(void)
{
    static int16_t s[48000];
    for (int i = 0; i < 48000; i++)
        s[i] = 1000;
    gmix_voice v;
    gmix_voice_start(&v, s, 48000, 1, 48000, 100);
    static int32_t big[1024 * 2];
    int played = 0;
    bool more = true;
    while (more && played < 100000) {
        memset(big, 0, sizeof big);
        more = gmix_voice_add(&v, big, 1024);
        for (int i = 0; i < 1024; i++)
            played += big[2 * i] != 0;
    }
    CHECK(played >= 44099 && played <= 44101);
}

static void test_clamp(void)
{
    int16_t s[1] = { 30000 };
    gmix_voice a, b;
    gmix_voice_start(&a, s, 1, 1, 44100, 100);
    gmix_voice_start(&b, s, 1, 1, 44100, 100);
    memset(acc, 0, sizeof acc);
    gmix_voice_add(&a, acc, 1);
    gmix_voice_add(&b, acc, 1);
    CHECK(acc[0] == 60000);
    int16_t out[2];
    gmix_clip(out, acc, 1);
    CHECK(out[0] == 32767 && out[1] == 32767);
    int32_t neg[2] = { -70000, -32768 };
    gmix_clip(out, neg, 1);
    CHECK(out[0] == -32768 && out[1] == -32768);
}

int main(void)
{
    test_mono_same();
    test_level();
    test_stereo();
    test_half_rate();
    test_high_rate_shrinks();
    test_clamp();
    if (failures) {
        printf("test_gmix: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_gmix: all %d checks passed\n", checks);
    return 0;
}
