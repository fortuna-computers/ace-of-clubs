// Host tests for the weather images of the art sheet (weather_art_data.c, 9.15c): sizes, something
// drawn, and an FVB that art_fvb can make of each (the 14/15-color rule of the importer).
#include <stdio.h>
#include <string.h>

#include "weather_art_data.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static int opaque(const art_image *a)
{
    int n = 0;
    for (int i = 0; i < a->w * a->h; i++)
        n += a->px[i] != ART_TRANSPARENT;
    return n;
}

static void check(const art_image *a, int w, int h, const char *name)
{
    uint8_t fvb[9 + 16 * 32];
    if (a->w != w || a->h != h || opaque(a) <= w) {
        fprintf(stderr, "%s: wrong size or empty\n", name);
        failures++;
    }
    if (art_fvb(a, 0, fvb, sizeof fvb) != (int)art_fvb_size(a)) {
        fprintf(stderr, "%s: art_fvb failed\n", name);
        failures++;
    }
}

#define KIND(n) check(&ART_WX_##n##_16, 16, 16, #n "_16"); check(&ART_WX_##n##_32, 32, 32, #n "_32")

int main(void)
{
    KIND(CLEAR); KIND(PARTLY); KIND(CLOUDY); KIND(FOG); KIND(DRIZZLE); KIND(RAIN);
    KIND(FREEZING); KIND(SNOW); KIND(SHOWERS); KIND(STORM);
    check(&ART_WX_CLEAR_16_NIGHT, 16, 16, "clear_16_night");
    check(&ART_WX_CLEAR_32_NIGHT, 32, 32, "clear_32_night");
    check(&ART_WX_PARTLY_16_NIGHT, 16, 16, "partly_16_night");
    check(&ART_WX_PARTLY_32_NIGHT, 32, 32, "partly_32_night");
    const art_image *digits[] = { &ART_WX_DIGIT_0, &ART_WX_DIGIT_1, &ART_WX_DIGIT_2, &ART_WX_DIGIT_3,
        &ART_WX_DIGIT_4, &ART_WX_DIGIT_5, &ART_WX_DIGIT_6, &ART_WX_DIGIT_7, &ART_WX_DIGIT_8,
        &ART_WX_DIGIT_9, &ART_WX_DIGIT_MINUS, &ART_WX_DIGIT_DEGREE };
    for (int i = 0; i < 12; i++)
        check(digits[i], 16, 24, "digit");
    CHECK(opaque(&ART_WX_DIGIT_8) > opaque(&ART_WX_DIGIT_1));   // 8 has every segment
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_weather_icons: ok");
    return failures != 0;
}
