// The volume drop-down on the card (wm.h; task 11.8b): the slider and the
// Speaker line under the bar's speaker icon, drawn and run by the WM.
// wm_menubar.c creates its popup (the open volume title's drop-down) and
// routes events here; the rules (layout, hit test, mapping) are wm_volume.c's.
#include "wm.h"

#include <ace/audio.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "wm_volume.h"

#define CHECK_MARK "\xE2\x9C\x93"      // U+2713
#define HID_SPACE 0x2C
#define HID_END 0x4D

static wm_vol_layout_t lay;
static int volume;                     // 0-100, as last read or set
static bool speaker;
static bool no_audio;                  // ENODEV: only "No audio" shows
static bool dragging;
static bool changed;                   // volume or speaker changed since volview_changed()

static void make_layout(const wm_menu_metrics *mx)
{
    wm_vol_layout(mx->font_w, mx->font_h, mx->row_h, &lay);
}

wm_rect volview_open(int title_x, const wm_menu_metrics *mx)
{
    int v = ace_audio_volume();
    int s = v < 0 ? -1 : ace_audio_speaker();
    no_audio = v < 0 || s < 0;
    volume = no_audio ? 0 : v;
    speaker = s > 0;
    dragging = false;
    changed = false;
    make_layout(mx);
    int w = lay.w + mx->shadow, h = lay.h + mx->shadow;
    int x = title_x + w > mx->screen_w ? mx->screen_w - w : title_x;
    return (wm_rect){ (int16_t)(x > 0 ? x : 0), (int16_t)mx->bar_h, (uint16_t)w, (uint16_t)h };
}

static void text_at(wm_cmd *c, int x, int y, uint8_t color, const char *s)
{
    WM_CMD(*c, fc_text, (int16_t)x, (int16_t)y, wm_theme_now.font, color, FC_TRANSPARENT, s,
           (uint16_t)strlen(s));
}

void volview_draw(uint16_t id)
{
    if (id == 0)
        return;
    const wm_theme *t = &wm_theme_now;
    wm_menu_metrics mx = bar_metrics();
    make_layout(&mx);
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, id, FC_PART_CLIENT);
    bar_draw_frame(&c, lay.w, lay.h);
    if (no_audio) {
        text_at(&c, lay.pad, lay.line_y, t->menu_disabled, "No audio");
        bar_present(&c, id);
        wm_cmd_flush(&c);
        return;
    }
    char line[24];
    snprintf(line, sizeof line, "Volume %d%%", volume);
    text_at(&c, lay.pad, lay.line_y, t->menu_text, line);
    // The track (empty part in the disabled color, filled part and knob in the highlight).
    int kx = wm_vol_knob_x(&lay, volume);
    WM_CMD(c, fc_rect, (int16_t)lay.track_x, (int16_t)lay.track_y, (uint16_t)(lay.track_w + 1),
           (uint16_t)lay.track_h, t->menu_disabled, true);
    WM_CMD(c, fc_rect, (int16_t)lay.track_x, (int16_t)lay.track_y, (uint16_t)(kx - lay.track_x + 1),
           (uint16_t)lay.track_h, t->highlight, true);
    int kh = lay.row_h - 2;
    WM_CMD(c, fc_rect, (int16_t)(kx - WM_VOL_KNOB_HALF), (int16_t)(lay.slider_y + 1),
           (uint16_t)(2 * WM_VOL_KNOB_HALF + 1), (uint16_t)kh, t->highlight, true);
    WM_CMD(c, fc_rect, (int16_t)(kx - WM_VOL_KNOB_HALF), (int16_t)(lay.slider_y + 1),
           (uint16_t)(2 * WM_VOL_KNOB_HALF + 1), (uint16_t)kh, t->edge, false);
    if (speaker)
        text_at(&c, lay.pad, lay.speaker_y + 1, t->menu_text, CHECK_MARK);
    text_at(&c, lay.pad + 2 * mx.font_w, lay.speaker_y + 1, t->menu_text, "Speaker");
    text_at(&c, lay.pad, lay.note_y, t->menu_disabled, "Headphones always on");
    bar_present(&c, id);
    wm_cmd_flush(&c);
}

static bool set_volume(int v)
{
    if (v == volume)
        return false;
    if (ace_audio_set_volume(v) != 0) {
        wm_log("volume: set %d failed: %s", v, strerror(errno));
        return false;
    }
    volume = v;
    changed = true;
    return true;
}

static bool toggle_speaker(void)
{
    if (ace_audio_set_speaker(!speaker) != 0) {
        wm_log("volume: speaker switch failed: %s", strerror(errno));
        return false;
    }
    speaker = !speaker;
    changed = true;
    return true;
}

bool volview_press(int x, int y)
{
    if (no_audio)
        return false;
    switch (wm_vol_hit(&lay, x, y)) {
    case WM_VOL_SLIDER:
        dragging = true;
        return set_volume(wm_vol_at(&lay, x));
    case WM_VOL_SPEAKER:
        return toggle_speaker();
    }
    return false;
}

bool volview_motion(int x, int y, uint8_t buttons)
{
    (void)y;
    if (!dragging)
        return false;
    if (!(buttons & 1)) {   // released where we saw nothing
        dragging = false;
        return false;
    }
    return set_volume(wm_vol_at(&lay, x));
}

bool volview_release(void)
{
    if (!dragging)
        return false;
    dragging = false;
    if (volume > 0)
        ace_beep();   // the new loudness, as feedback
    return false;
}

bool volview_key(uint8_t hid)
{
    if (no_audio)
        return false;
    switch (hid) {
    case WM_HID_LEFT:
    case WM_HID_DOWN:
        return set_volume(wm_vol_step(volume, -WM_VOL_STEP));
    case WM_HID_RIGHT:
    case WM_HID_UP:
        return set_volume(wm_vol_step(volume, WM_VOL_STEP));
    case WM_HID_HOME:
        return set_volume(0);
    case HID_END:
        return set_volume(100);
    case HID_SPACE:
    case WM_HID_ENTER:
    case WM_HID_KP_ENTER:
        return toggle_speaker();
    }
    return false;
}

bool volview_changed(void)
{
    bool c = changed;
    changed = false;
    return c;
}
