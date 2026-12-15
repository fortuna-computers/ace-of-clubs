// The volume drop-down's rules (task 11.8b): the layout of the popup the bar's
// speaker icon opens, the slider's mapping between pointer and volume, the
// hit test and the icon's waves. Plain C, host-tested
// (test/test_wm_volume.c); wm_volview.c puts it on the card.
#pragma once

#define WM_VOL_NOTE_CHARS 21       // "Headphones always on", the widest line
#define WM_VOL_KNOB_HALF 3         // the knob is 7 px wide, centered on the value
#define WM_VOL_STEP 5              // Left/Right/Up/Down

typedef struct {
    int w, h;                      // the popup, without the shadow
    int pad;
    int line_y;                    // the "Volume N%" text row
    int slider_y;                  // the slider's row (height row_h)
    int track_x, track_y, track_w, track_h;   // the track: value v is at track_x + v
    int speaker_y;                 // the "Speaker" check row (height row_h)
    int note_y;                    // "Headphones always on"
    int row_h;
} wm_vol_layout_t;

// From the font's cell and the row height (the menus' metrics).
void wm_vol_layout(int font_w, int font_h, int row_h, wm_vol_layout_t *out);

// Volume 0-100 for a pointer x (clamped: left of the track 0, right 100).
int wm_vol_at(const wm_vol_layout_t *l, int x);
// The knob's centre x for volume v.
int wm_vol_knob_x(const wm_vol_layout_t *l, int v);

enum { WM_VOL_NONE, WM_VOL_SLIDER, WM_VOL_SPEAKER };
// What a press at (x, y), in the popup's own coordinates, hits.
int wm_vol_hit(const wm_vol_layout_t *l, int x, int y);

// Waves to draw on the bar icon: 0 at volume 0, 1 for 1-33, 2 for 34-66,
// 3 for 67-100.
int wm_vol_waves(int v);

// v moved by delta, clamped to 0-100.
int wm_vol_step(int v, int delta);
