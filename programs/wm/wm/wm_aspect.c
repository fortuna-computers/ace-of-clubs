// See wm_aspect.h.
#include "wm_aspect.h"

uint8_t wm_want_resolution(const FcInfo *info, bool refused)
{
    if (!refused && (info->resolutions_single & FC_RES_848X480) != 0)
        return FC_RESOLUTION_848X480;
    return FC_RESOLUTION_640X480;
}

wm_rect wm_aspect_refit(wm_rect outer, int screen_w, int screen_h)
{
    if (outer.w > screen_w)
        outer.w = (uint16_t)screen_w;
    if (outer.h > screen_h)
        outer.h = (uint16_t)screen_h;
    if (outer.x + (int)outer.w > screen_w)
        outer.x = (int16_t)(screen_w - outer.w);
    if (outer.y + (int)outer.h > screen_h)
        outer.y = (int16_t)(screen_h - outer.h);
    return outer;
}
