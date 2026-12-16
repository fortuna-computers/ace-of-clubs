// Host test for play_core.c.
#include <stdio.h>
#include <string.h>

#include "play_core.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void time_is(uint32_t frames, uint32_t rate, const char *want)
{
    char b[32];
    play_fmt_time(b, sizeof b, frames, rate);
    if (strcmp(b, want)) printf("time: got '%s' want '%s'\n", b, want);
    CHECK(!strcmp(b, want));
}

static void info_is(af_info_t i, const char *want)
{
    char b[96];
    play_fmt_info(b, sizeof b, &i);
    if (strcmp(b, want)) printf("info: got '%s' want '%s'\n", b, want);
    CHECK(!strcmp(b, want));
}

static int keys(const char *s)
{
    int st = 0, k = 0;
    for (; *s; s++) k = play_key_feed(&st, (unsigned char)*s);
    return k;
}

int main(void)
{
    time_is(0, 44100, "0:00");
    time_is(59 * 44100, 44100, "0:59");
    time_is(60 * 44100, 44100, "1:00");
    time_is(205 * 44100, 44100, "3:25");
    time_is(3723 * 8000, 8000, "1:02:03");
    time_is(4000, 8000, "0:00");
    time_is(100, 0, "0:00");

    info_is((af_info_t){AF_MP3, 44100, 2, 44100 * 205, true, 0, false, 2, 128, 0}, "44100 Hz, MP3 128 kbps, stereo, 3:25");
    info_is((af_info_t){AF_MOD, 44100, 2, 44100 * 151, true, 0, false, 0, 0, 4}, "MOD, 4 channels, 2:31");
    info_is((af_info_t){AF_MOD, 44100, 2, 44100 * 5, true, 0, false, 0, 0, 1}, "MOD, 1 channel, 0:05");
    info_is((af_info_t){AF_XM, 44100, 2, 44100 * 192, false, 0, false, 0, 0, 8}, "XM, 8 channels, 3:12");
    info_is((af_info_t){AF_MP3, 22050, 1, 22050 * 65, false, 0, false, 1, 64, 0}, "22050 Hz, MP3 64 kbps, mono, ~1:05");
    info_is((af_info_t){AF_WAV, 44100, 2, 0, true, 16, false, 2, 0, 0}, "44100 Hz, 16-bit, stereo, 0:00");
    info_is((af_info_t){AF_WAV, 8000, 1, 4000, true, 8, false, 1, 0, 0}, "8000 Hz, 8-bit, mono, 0:00");
    info_is((af_info_t){AF_WAV, 48000, 2, 48000 * 205, true, 32, true, 2, 0, 0}, "48000 Hz, float, stereo, 3:25");
    info_is((af_info_t){AF_WAV, 44100, 2, 44100, true, 16, false, 6, 0, 0}, "44100 Hz, 16-bit, 6 channels, 0:01");

    CHECK(play_seek_target(100000, 5, 8000, 1000000) == 140000);
    CHECK(play_seek_target(100000, -5, 8000, 1000000) == 60000);
    CHECK(play_seek_target(10000, -5, 8000, 1000000) == 0);
    CHECK(play_seek_target(990000, 5, 8000, 1000000) == 1000000);
    CHECK(play_seek_target(0, 0, 8000, 0) == 0);

    CHECK(keys(" ") == PLAY_KEY_PAUSE);
    CHECK(keys("\x03") == PLAY_KEY_QUIT);
    CHECK(keys("n") == PLAY_KEY_NEXT);
    CHECK(keys("q") == PLAY_KEY_QUIT);
    CHECK(keys("\x1b[C") == PLAY_KEY_RIGHT);
    CHECK(keys("\x1b[D") == PLAY_KEY_LEFT);
    CHECK(keys("\x1b[A") == PLAY_KEY_NONE);
    CHECK(keys("\x1bx") == PLAY_KEY_NONE);
    CHECK(keys("\x1bxq") == PLAY_KEY_QUIT);   // the lone ESC does not eat later keys
    CHECK(keys("z") == PLAY_KEY_NONE);

    printf("test_play: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
