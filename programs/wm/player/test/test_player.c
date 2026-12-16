#include <stdio.h>
#include <string.h>

#include "player_core.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_segments(void)
{
    // Every digit: the lit segments by bit (a=1 b=2 c=4 d=8 e=16 f=32 g=64).
    CHECK(pl_segments('0') == 0x3f && pl_segments('1') == 0x06 && pl_segments('2') == 0x5b);
    CHECK(pl_segments('3') == 0x4f && pl_segments('4') == 0x66 && pl_segments('5') == 0x6d);
    CHECK(pl_segments('6') == 0x7d && pl_segments('7') == 0x07 && pl_segments('8') == 0x7f);
    CHECK(pl_segments('9') == 0x6f);
    CHECK(pl_segments('-') == 0x40 && pl_segments(' ') == 0 && pl_segments('x') == 0);
    CHECK(pl_segments('8') == 0x7f && (pl_segments('9') & ~pl_segments('8')) == 0);
}

static void test_title(void)
{
    char o[32];
    pl_title_window("short", 22, 0, o, sizeof o);
    CHECK(!strcmp(o, "short"));
    pl_title_window("short", 22, 7, o, sizeof o);
    CHECK(!strcmp(o, "short"));
    pl_title_window("abcdefghij", 4, 0, o, sizeof o);
    CHECK(!strcmp(o, "abcd"));
    pl_title_window("abcdefghij", 4, 1, o, sizeof o);
    CHECK(!strcmp(o, "bcde"));
    pl_title_window("abcdefghij", 4, 8, o, sizeof o);     // through the separator
    CHECK(!strcmp(o, "ij  "));
    pl_title_window("abcdefghij", 4, 10, o, sizeof o);
    CHECK(!strcmp(o, "   *"));
    pl_title_window("abcdefghij", 4, 12, o, sizeof o);
    CHECK(!strcmp(o, " ***"));
    pl_title_window("abcdefghij", 4, 19, o, sizeof o);    // wraps: one cycle is 19
    CHECK(!strcmp(o, "abcd"));
    pl_title_window("abcdefghij", 4, 19 * 5 + 2, o, sizeof o);
    CHECK(!strcmp(o, "cdef"));
    pl_title_window("abcdefghij", 8, 0, o, 4);            // n limits the output
    CHECK(!strcmp(o, "abc"));
}

static void test_playlist(void)
{
    const char *names[] = { "b.wav", "Song.WAV", "notes.txt", "A.Wav", "c.MP3", "d.wav", ".wav", "dir", "e.MOD", "f.xm" };
    const char *out[10];
    int cur;
    int n = pl_playlist(names, 10, "d.wav", out, 10, &cur);
    CHECK(n == 7);
    CHECK(!strcmp(out[0], "A.Wav") && !strcmp(out[1], "b.wav") && !strcmp(out[2], "c.MP3") &&
          !strcmp(out[3], "d.wav") && !strcmp(out[4], "e.MOD") && !strcmp(out[5], "f.xm") && !strcmp(out[6], "Song.WAV"));
    CHECK(cur == 3);
    n = pl_playlist(names, 10, "Song.WAV", out, 10, &cur);
    CHECK(n == 7 && cur == 6);
    n = pl_playlist(names, 10, "nothere.wav", out, 10, &cur);
    CHECK(n == 7 && cur == -1);
    n = pl_playlist(names, 10, NULL, out, 10, NULL);
    CHECK(n == 7);
    n = pl_playlist(names, 10, "Song.WAV", out, 2, &cur);    // the first two in order
    CHECK(n == 2 && !strcmp(out[0], "A.Wav") && !strcmp(out[1], "b.wav") && cur == -1);
    n = pl_playlist(names, 10, "A.Wav", out, 0, &cur);
    CHECK(n == 0 && cur == -1);
    n = pl_playlist(names, 0, "A.Wav", out, 10, &cur);
    CHECK(n == 0 && cur == -1);
}

static void test_seek(void)
{
    CHECK(!pl_prev_restarts(0, 44100) && !pl_prev_restarts(2 * 44100 + 44100 * 9 / 10, 44100));
    CHECK(!pl_prev_restarts(3 * 44100, 44100));
    CHECK(pl_prev_restarts(3 * 44100 + 4410, 44100));

    CHECK(pl_x_to_frame(0, 272, 1000000) == 0);
    CHECK(pl_x_to_frame(136, 272, 1000000) == 500000);
    CHECK(pl_x_to_frame(271, 272, 1000000) == 271 * 1000000ull / 272);
    CHECK(pl_x_to_frame(-5, 272, 1000000) == 0);
    CHECK(pl_x_to_frame(999, 272, 1000000) == pl_x_to_frame(271, 272, 1000000));
    CHECK(pl_x_to_frame(10, 272, 0) == 0 && pl_x_to_frame(10, 0, 100) == 0);
    CHECK(pl_x_to_frame(271, 272, 4000000000u) < 4000000000u);   // no 32-bit overflow

    CHECK(pl_frame_to_x(0, 272, 1000000) == 0);
    CHECK(pl_frame_to_x(500000, 272, 1000000) == 135);
    CHECK(pl_frame_to_x(1000000, 272, 1000000) == 271);
    CHECK(pl_frame_to_x(2000000, 272, 1000000) == 271);
    CHECK(pl_frame_to_x(5, 272, 0) == 0);
    CHECK(pl_frame_to_x(4000000000u, 272, 4000000000u) == 271);
}

int main(void)
{
    test_segments();
    test_title();
    test_playlist();
    test_seek();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
