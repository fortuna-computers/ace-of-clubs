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

// Image slots, in the same shape.
static int icon_slot[2][WX_KIND_COUNT][2];
static bool allocated;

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
