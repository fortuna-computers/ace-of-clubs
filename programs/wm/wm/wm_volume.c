// The volume drop-down's rules (wm_volume.h, task 11.8b).
#include "wm_volume.h"

void wm_vol_layout(int font_w, int font_h, int row_h, wm_vol_layout_t *out)
{
    int pad = 4;
    int slider_w = 100 + 2 * WM_VOL_KNOB_HALF;
    int text_w = WM_VOL_NOTE_CHARS * font_w;
    int inner = slider_w > text_w ? slider_w : text_w;
    int w = inner + 2 * pad;
    int y = pad;
    *out = (wm_vol_layout_t){ .w = w, .pad = pad, .row_h = row_h };
    out->line_y = y + 1;
    y += row_h;
    out->slider_y = y;
    out->track_w = 100;
    out->track_h = 4;
    out->track_x = (w - 100) / 2;
    out->track_y = y + (row_h - out->track_h) / 2;
    y += row_h + 2;
    out->speaker_y = y;
    y += row_h;
    out->note_y = y + 1;
    y += row_h + pad;
    out->h = y;
    (void)font_h;
}

int wm_vol_at(const wm_vol_layout_t *l, int x)
{
    int v = x - l->track_x;
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

int wm_vol_knob_x(const wm_vol_layout_t *l, int v)
{
    return l->track_x + (v < 0 ? 0 : v > 100 ? 100 : v);
}

int wm_vol_hit(const wm_vol_layout_t *l, int x, int y)
{
    if (x < 0 || x >= l->w)
        return WM_VOL_NONE;
    if (y >= l->slider_y && y < l->slider_y + l->row_h && x >= l->track_x - WM_VOL_KNOB_HALF
        && x <= l->track_x + 100 + WM_VOL_KNOB_HALF)
        return WM_VOL_SLIDER;
    if (y >= l->speaker_y && y < l->speaker_y + l->row_h)
        return WM_VOL_SPEAKER;
    return WM_VOL_NONE;
}

int wm_vol_waves(int v)
{
    return v <= 0 ? 0 : v <= 33 ? 1 : v <= 66 ? 2 : 3;
}

int wm_vol_step(int v, int delta)
{
    v += delta;
    return v < 0 ? 0 : v > 100 ? 100 : v;
}
