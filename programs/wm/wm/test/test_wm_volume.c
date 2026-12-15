// Host unit tests for the volume drop-down's rules (wm_volume.c, task 11.8b).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>

#include "wm_volume.h"

static const int fonts[][2] = { { 6, 8 }, { 8, 8 }, { 8, 14 }, { 8, 16 } };
#define NFONTS ((int)(sizeof fonts / sizeof fonts[0]))

static void layout_of(int f, wm_vol_layout_t *l)
{
    wm_vol_layout(fonts[f][0], fonts[f][1], fonts[f][1] + 2, l);
}

static void test_at(void)
{
    wm_vol_layout_t l;
    layout_of(1, &l);
    assert(wm_vol_at(&l, l.track_x) == 0);
    assert(wm_vol_at(&l, l.track_x + 100) == 100);
    assert(wm_vol_at(&l, l.track_x - 20) == 0);
    assert(wm_vol_at(&l, l.track_x + 300) == 100);
    assert(wm_vol_at(&l, l.track_x + 50) == 50);
    for (int x = l.track_x; x <= l.track_x + 100; x++) {
        int d = wm_vol_knob_x(&l, wm_vol_at(&l, x)) - x;
        assert(d >= -1 && d <= 1);
    }
}

static void test_hit(void)
{
    for (int f = 0; f < NFONTS; f++) {
        wm_vol_layout_t l;
        layout_of(f, &l);
        int mid = l.slider_y + l.row_h / 2;
        assert(wm_vol_hit(&l, l.track_x + 50, mid) == WM_VOL_SLIDER);
        assert(wm_vol_hit(&l, l.track_x - WM_VOL_KNOB_HALF, mid) == WM_VOL_SLIDER);
        assert(wm_vol_hit(&l, l.track_x + 100 + WM_VOL_KNOB_HALF, mid) == WM_VOL_SLIDER);
        assert(wm_vol_hit(&l, l.track_x + 100 + WM_VOL_KNOB_HALF + 1, mid) == WM_VOL_NONE);
        assert(wm_vol_hit(&l, l.w / 2, l.speaker_y + 1) == WM_VOL_SPEAKER);
        assert(wm_vol_hit(&l, 0, l.speaker_y + l.row_h - 1) == WM_VOL_SPEAKER);
        assert(wm_vol_hit(&l, l.w / 2, l.line_y) == WM_VOL_NONE);
        assert(wm_vol_hit(&l, l.w / 2, l.note_y) == WM_VOL_NONE);
        assert(wm_vol_hit(&l, -1, mid) == WM_VOL_NONE);
        assert(wm_vol_hit(&l, l.w, l.speaker_y + 1) == WM_VOL_NONE);
        assert(wm_vol_hit(&l, l.w / 2, l.h + 5) == WM_VOL_NONE);
    }
}

static void test_waves(void)
{
    assert(wm_vol_waves(0) == 0);
    assert(wm_vol_waves(1) == 1 && wm_vol_waves(33) == 1);
    assert(wm_vol_waves(34) == 2 && wm_vol_waves(66) == 2);
    assert(wm_vol_waves(67) == 3 && wm_vol_waves(100) == 3);
}

static void test_step(void)
{
    assert(wm_vol_step(50, WM_VOL_STEP) == 55);
    assert(wm_vol_step(98, WM_VOL_STEP) == 100);
    assert(wm_vol_step(2, -WM_VOL_STEP) == 0);
}

static void test_layout(void)
{
    for (int f = 0; f < NFONTS; f++) {
        wm_vol_layout_t l;
        layout_of(f, &l);
        assert(l.line_y >= 0 && l.line_y + fonts[f][1] <= l.slider_y);
        assert(l.slider_y + l.row_h <= l.speaker_y);
        assert(l.track_y >= l.slider_y && l.track_y + l.track_h <= l.slider_y + l.row_h);
        assert(l.speaker_y + l.row_h <= l.note_y);
        assert(l.note_y + fonts[f][1] <= l.h);
        assert(l.track_x - WM_VOL_KNOB_HALF >= 0 && l.track_x + 100 + WM_VOL_KNOB_HALF < l.w);
        assert(WM_VOL_NOTE_CHARS * fonts[f][0] <= l.w);
    }
}

int main(void)
{
    test_at();
    test_hit();
    test_waves();
    test_step();
    test_layout();
    printf("test_wm_volume: ok\n");
    return 0;
}
