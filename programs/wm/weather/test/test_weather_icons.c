// Host tests for the weather icons and digits (weather_icons_art.c, 17.17e).
#include <stdio.h>
#include <string.h>

#include "weather_icons_art.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

// Checks the header, the length and that at most 15 colors besides 0 are used (14 + transparent);
// returns the number of opaque pixels.
static int check_image(const uint8_t *f, int len, int w, int h)
{
    int stride = (w + 1) / 2;
    CHECK(len == 9 + stride * h);
    CHECK(f[0] == 'F' && f[1] == 'B' && f[2] == 1);
    CHECK(f[3] == w && f[4] == 0 && f[5] == h && f[6] == 0);
    CHECK(f[7] == 0 && f[8] == 0);
    int seen[16] = { 0 }, opaque = 0, colors = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t b = f[9 + y * stride + x / 2];
            int v = x % 2 == 0 ? b >> 4 : b & 15;
            seen[v] = 1;
            opaque += v != 0;
        }
    for (int v = 1; v < 16; v++)
        colors += seen[v];
    CHECK(colors <= 14);
    return opaque;
}

int main(void)
{
    uint8_t img[WX_ART_MAX];
    for (int k = 0; k < WX_KIND_COUNT; k++)
        for (int size = 16; size <= 32; size *= 2)
            for (int day = 0; day < 2; day++) {
                int len = wx_art_icon((wx_kind)k, day, size, img, sizeof img);
                CHECK(len > 0);
                if (len > 0)
                    CHECK(check_image(img, len, size, size) > size);     // something is drawn
            }
    // Night differs from day only for the kinds that have a night picture.
    uint8_t a[WX_ART_MAX], b[WX_ART_MAX];
    for (int k = 0; k < WX_KIND_COUNT; k++) {
        wx_art_icon((wx_kind)k, true, 32, a, sizeof a);
        wx_art_icon((wx_kind)k, false, 32, b, sizeof b);
        CHECK((memcmp(a, b, 9 + 16 * 32) != 0) == wx_art_has_night((wx_kind)k));
    }
    CHECK(wx_art_has_night(WX_CLEAR) && wx_art_has_night(WX_PARTLY) && !wx_art_has_night(WX_RAIN));
    // Bad arguments.
    CHECK(wx_art_icon(WX_KIND_COUNT, true, 16, img, sizeof img) == -1);
    CHECK(wx_art_icon(WX_RAIN, true, 24, img, sizeof img) == -1);
    CHECK(wx_art_icon(WX_RAIN, true, 32, img, 100) == -1);
    // Digits.
    const int chars[] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '-', 0xB0 };
    int ink[12];
    for (int i = 0; i < 12; i++) {
        int len = wx_art_digit(chars[i], img, sizeof img);
        CHECK(len > 0);
        ink[i] = len > 0 ? check_image(img, len, WX_DIGIT_W, WX_DIGIT_H) : 0;
        CHECK(ink[i] > 0);
    }
    CHECK(ink[8] > ink[1]);            // 8 has every segment, 1 has two
    CHECK(wx_art_digit('x', img, sizeof img) == -1);
    CHECK(wx_art_digit(' ', img, sizeof img) == -1);
    CHECK(wx_art_digit('5', img, 10) == -1);
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_weather_icons: ok");
    return failures != 0;
}
