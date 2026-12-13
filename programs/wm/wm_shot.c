// Screenshots' rules (wm_shot.h, task 12.3b).
#include "wm_shot.h"

#include <errno.h>

int wm_shot_begin(wm_shot_state *s, uint8_t what, uint8_t card_protocol, const wm_rect *focused,
                  uint32_t client, uint16_t req, wm_rect *r)
{
    if (s->active)
        return EBUSY;
    if (card_protocol < WM_SHOT_CARD_PROTOCOL)
        return ENOTSUP;
    if (what != WM_SHOT_SCREEN && what != WM_SHOT_WINDOW)
        return EINVAL;
    *r = (wm_rect){ 0, 0, 0, 0 };
    if (what == WM_SHOT_WINDOW) {
        if (focused == NULL)
            return ENOENT;
        // The card takes unsigned corners: a frame past the left or top
        // edge is cut there (the card clips the rest).
        int x = focused->x, y = focused->y, w = focused->w, h = focused->h;
        if (x < 0) {
            w += x;
            x = 0;
        }
        if (y < 0) {
            h += y;
            y = 0;
        }
        if (w <= 0 || h <= 0)
            return EIO;
        *r = (wm_rect){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h };
    }
    *s = (wm_shot_state){ .active = true, .client = client, .req = req };
    return 0;
}

void wm_shot_asked(wm_shot_state *s, long now)
{
    s->asked = true;
    s->asked_at = now;
}

bool wm_shot_chunk(wm_shot_state *s, const FcScreenshotChunk *c, int *status)
{
    if (!s->active || !s->asked)
        return false;
    s->asked = false;
    s->bytes += c->length;
    *status = -1;
    if (c->last) {
        *status = s->bytes == 0 ? EIO : 0;
        s->active = false;
    }
    return true;
}

bool wm_shot_overdue(wm_shot_state *s, long now)
{
    if (!s->active || !s->asked || now - s->asked_at < WM_SHOT_WAIT_MS)
        return false;
    s->active = false;
    s->asked = false;
    return true;
}
