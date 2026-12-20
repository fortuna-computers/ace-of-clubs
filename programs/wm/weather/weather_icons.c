#include "weather_icons.h"

#include <stdint.h>
#include <stdio.h>
#include <wm_client.h>

#include "art.h"
#include "weather_art_data.h"

// The pictures are in the art sheet (art/ui/sheet.png, group weather; task 9.15).

#define NIGHT_NONE NULL
#define IMG_MAX (9 + 16 * 32)   // bytes of the largest image (32x32 icon, FVB of art_fvb)

// icon[size index][kind][night]: night is the day image for kinds without a night one.
static const art_image *const ICONS[2][WX_KIND_COUNT][2] = {
    { [WX_CLEAR] = { &ART_WX_CLEAR_16, &ART_WX_CLEAR_16_NIGHT },
      [WX_PARTLY] = { &ART_WX_PARTLY_16, &ART_WX_PARTLY_16_NIGHT },
      [WX_CLOUDY] = { &ART_WX_CLOUDY_16 }, [WX_FOG] = { &ART_WX_FOG_16 },
      [WX_DRIZZLE] = { &ART_WX_DRIZZLE_16 }, [WX_RAIN] = { &ART_WX_RAIN_16 },
      [WX_FREEZING] = { &ART_WX_FREEZING_16 }, [WX_SNOW] = { &ART_WX_SNOW_16 },
      [WX_SHOWERS] = { &ART_WX_SHOWERS_16 }, [WX_STORM] = { &ART_WX_STORM_16 } },
    { [WX_CLEAR] = { &ART_WX_CLEAR_32, &ART_WX_CLEAR_32_NIGHT },
      [WX_PARTLY] = { &ART_WX_PARTLY_32, &ART_WX_PARTLY_32_NIGHT },
      [WX_CLOUDY] = { &ART_WX_CLOUDY_32 }, [WX_FOG] = { &ART_WX_FOG_32 },
      [WX_DRIZZLE] = { &ART_WX_DRIZZLE_32 }, [WX_RAIN] = { &ART_WX_RAIN_32 },
      [WX_FREEZING] = { &ART_WX_FREEZING_32 }, [WX_SNOW] = { &ART_WX_SNOW_32 },
      [WX_SHOWERS] = { &ART_WX_SHOWERS_32 }, [WX_STORM] = { &ART_WX_STORM_32 } },
};

// Digit images by glyph (0-9, '-', degree).
static const art_image *const DIGITS[12] = {
    &ART_WX_DIGIT_0, &ART_WX_DIGIT_1, &ART_WX_DIGIT_2, &ART_WX_DIGIT_3, &ART_WX_DIGIT_4,
    &ART_WX_DIGIT_5, &ART_WX_DIGIT_6, &ART_WX_DIGIT_7, &ART_WX_DIGIT_8, &ART_WX_DIGIT_9,
    &ART_WX_DIGIT_MINUS, &ART_WX_DIGIT_DEGREE,
};
static const int DIGIT_CHARS[12] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '-', 0xB0 };

// Image slots, in the same shape.
static int icon_slot[2][WX_KIND_COUNT][2];
static int digit_slot[12];
static bool allocated;

static int digit_index(int c)
{
    for (int i = 0; i < 12; i++)
        if (DIGIT_CHARS[i] == c)
            return i;
    return -1;
}

static int upload(int *slot, const art_image *art)
{
    uint8_t img[IMG_MAX];
    int len = art_fvb(art, 0, img, sizeof img);
    if (len < 0)
        return -1;
    if (*slot < 0 && (*slot = wm_image_alloc()) < 0)
        return -1;
    return wm_upload(*slot, img, (size_t)len);
}

int wx_icons_upload(void)
{
    if (!allocated) {
        for (int s = 0; s < 2; s++)
            for (int k = 0; k < WX_KIND_COUNT; k++)
                icon_slot[s][k][0] = icon_slot[s][k][1] = -1;
        for (int i = 0; i < 12; i++)
            digit_slot[i] = -1;
        allocated = true;
    }
    for (int s = 0; s < 2; s++)
        for (int k = 0; k < WX_KIND_COUNT; k++)
            for (int night = 0; night < 2; night++) {
                if (ICONS[s][k][night] == NIGHT_NONE)
                    continue;
                if (upload(&icon_slot[s][k][night], ICONS[s][k][night]) < 0) {
                    perror("weather: icons upload");
                    return -1;
                }
            }
    for (int i = 0; i < 12; i++)
        if (upload(&digit_slot[i], DIGITS[i]) < 0) {
            perror("weather: digits upload");
            return -1;
        }
    return 0;
}

int wx_icon(wx_kind k, bool day, int size)
{
    if (!allocated || (unsigned)k >= WX_KIND_COUNT || (size != 16 && size != 32))
        return -1;
    int s = size == 16 ? 0 : 1;
    int night = !day && ICONS[s][k][1] != NIGHT_NONE;
    return icon_slot[s][k][night];
}

int wx_digit(int c)
{
    int i = digit_index(c);
    return allocated && i >= 0 ? digit_slot[i] : -1;
}
