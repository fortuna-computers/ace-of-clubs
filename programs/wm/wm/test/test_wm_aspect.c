// Host unit tests for the desktop's aspect rules (wm_aspect.c, task 16.46c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>

#include "wm_aspect.h"

static void test_want_resolution(void)
{
    FcInfo i = { .resolutions_single = FC_RES_640X480 | FC_RES_640X240 | FC_RES_320X240 };
    assert(wm_want_resolution(&i, false) == FC_RESOLUTION_640X480);   // 4:3 monitor
    i.resolutions_single |= FC_RES_848X480;
    assert(wm_want_resolution(&i, false) == FC_RESOLUTION_848X480);   // 16:9
    assert(wm_want_resolution(&i, true) == FC_RESOLUTION_640X480);    // refused once
}

static void test_refit_shrink(void)
{
    wm_rect r = wm_aspect_refit((wm_rect){ 700, 20, 300, 200 }, 640, 480);
    assert(r.x == 340 && r.y == 20 && r.w == 300 && r.h == 200);
    r = wm_aspect_refit((wm_rect){ 10, 10, 700, 200 }, 640, 480);   // wider than the screen
    assert(r.x == 0 && r.w == 640);
    r = wm_aspect_refit((wm_rect){ 5, 400, 100, 200 }, 640, 480);   // sticks out below
    assert(r.y == 280 && r.h == 200);
    r = wm_aspect_refit((wm_rect){ 5, 0, 100, 600 }, 640, 480);
    assert(r.y == 0 && r.h == 480);
}

static void test_refit_leaves_alone(void)
{
    wm_rect in = { 0, 0, 300, 200 };
    wm_rect r = wm_aspect_refit(in, 640, 480);
    assert(r.x == 0 && r.y == 0 && r.w == 300 && r.h == 200);
    in = (wm_rect){ 500, 20, 300, 200 };   // growing: 848 holds it
    r = wm_aspect_refit(in, 848, 480);
    assert(r.x == 500 && r.w == 300);
    in = (wm_rect){ -20, 10, 100, 100 };   // partly past the left edge: not our business
    r = wm_aspect_refit(in, 640, 480);
    assert(r.x == -20);
}

int main(void)
{
    test_want_resolution();
    test_refit_shrink();
    test_refit_leaves_alone();
    printf("test_wm_aspect: all passed\n");
    return 0;
}
