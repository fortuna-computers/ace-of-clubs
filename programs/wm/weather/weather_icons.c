#include "weather_icons.h"

#include <stdint.h>
#include <stdio.h>
#include <wm_client.h>

#include "weather_icons_art.h"

// Image slots: icon[size index][kind][night], digit by glyph (0-9, '-', degree).
static int icon_slot[2][WX_KIND_COUNT][2];
static int digit_slot[12];
static bool allocated;

static const int DIGIT_CHARS[12] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '-', 0xB0 };

static int digit_index(int c)
{
    for (int i = 0; i < 12; i++)
        if (DIGIT_CHARS[i] == c)
            return i;
    return -1;
}

static int upload(int *slot, const uint8_t *img, int len)
{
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
    uint8_t img[WX_ART_MAX];
    for (int s = 0; s < 2; s++)
        for (int k = 0; k < WX_KIND_COUNT; k++)
            for (int night = 0; night < 2; night++) {
                if (night && !wx_art_has_night((wx_kind)k))
                    continue;
                int len = wx_art_icon((wx_kind)k, !night, s == 0 ? 16 : 32, img, sizeof img);
                if (len < 0 || upload(&icon_slot[s][k][night], img, len) < 0) {
                    perror("weather: icons upload");
                    return -1;
                }
            }
    for (int i = 0; i < 12; i++) {
        int len = wx_art_digit(DIGIT_CHARS[i], img, sizeof img);
        if (len < 0 || upload(&digit_slot[i], img, len) < 0) {
            perror("weather: digits upload");
            return -1;
        }
    }
    return 0;
}

int wx_icon(wx_kind k, bool day, int size)
{
    if (!allocated || (unsigned)k >= WX_KIND_COUNT || (size != 16 && size != 32))
        return -1;
    int night = !day && wx_art_has_night(k);
    return icon_slot[size == 16 ? 0 : 1][k][night];
}

int wx_digit(int c)
{
    int i = digit_index(c);
    return allocated && i >= 0 ? digit_slot[i] : -1;
}
