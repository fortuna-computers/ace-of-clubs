// Host unit tests for the screenshots' rules (wm_shot.c, task 12.3b). Run
// with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "wm_shot.h"

static FcScreenshotChunk chunk(uint8_t length, bool last)
{
    return (FcScreenshotChunk){ .last = last, .length = length };
}

static void test_begin_checks(void)
{
    wm_shot_state s = { 0 };
    wm_rect r;
    wm_rect win = { 100, 50, 300, 200 };
    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 3, NULL, 1, 1, &r) == ENOTSUP);
    assert(wm_shot_begin(&s, 2, 4, NULL, 1, 1, &r) == EINVAL);
    assert(wm_shot_begin(&s, WM_SHOT_WINDOW, 4, NULL, 1, 1, &r) == ENOENT);
    assert(!s.active);

    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, &win, 7, 9, &r) == 0);
    assert(s.active && s.client == 7 && s.req == 9);
    assert(r.x == 0 && r.y == 0 && r.w == 0 && r.h == 0);   // whole screen
    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, NULL, 8, 1, &r) == EBUSY);
    assert(s.client == 7);

    s = (wm_shot_state){ 0 };
    assert(wm_shot_begin(&s, WM_SHOT_WINDOW, 5, &win, 1, 1, &r) == 0);
    assert(r.x == 100 && r.y == 50 && r.w == 300 && r.h == 200);

    s = (wm_shot_state){ 0 };   // past the left and top edges: cut there
    win = (wm_rect){ -20, -5, 300, 200 };
    assert(wm_shot_begin(&s, WM_SHOT_WINDOW, 4, &win, 1, 1, &r) == 0);
    assert(r.x == 0 && r.y == 0 && r.w == 280 && r.h == 195);

    s = (wm_shot_state){ 0 };   // nothing of it on screen
    win = (wm_rect){ -300, 10, 300, 200 };
    assert(wm_shot_begin(&s, WM_SHOT_WINDOW, 4, &win, 1, 1, &r) == EIO);
    assert(!s.active);
}

static void test_chunks(void)
{
    wm_shot_state s = { 0 };
    wm_rect r;
    int status;
    FcScreenshotChunk full = chunk(FC_SCREENSHOT_CHUNK_MAX, false);
    assert(!wm_shot_chunk(&s, &full, &status));   // no shot

    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, NULL, 1, 1, &r) == 0);
    assert(!wm_shot_chunk(&s, &full, &status));   // not asked for
    wm_shot_asked(&s, 1000);
    assert(wm_shot_chunk(&s, &full, &status) && status == -1 && s.active && !s.asked);
    wm_shot_asked(&s, 1010);
    FcScreenshotChunk end = chunk(17, true);
    assert(wm_shot_chunk(&s, &end, &status) && status == 0 && !s.active);
    assert(s.bytes == FC_SCREENSHOT_CHUNK_MAX + 17);

    // An empty last chunk after data: the file just ended.
    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, NULL, 1, 2, &r) == 0);
    wm_shot_asked(&s, 0);
    assert(wm_shot_chunk(&s, &full, &status) && status == -1);
    wm_shot_asked(&s, 0);
    FcScreenshotChunk empty = chunk(0, true);
    assert(wm_shot_chunk(&s, &empty, &status) && status == 0);

    // An empty last chunk first: no picture.
    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, NULL, 1, 3, &r) == 0);
    wm_shot_asked(&s, 0);
    assert(wm_shot_chunk(&s, &empty, &status) && status == EIO && !s.active);
}

static void test_overdue(void)
{
    wm_shot_state s = { 0 };
    wm_rect r;
    int status;
    assert(wm_shot_begin(&s, WM_SHOT_SCREEN, 4, NULL, 1, 1, &r) == 0);
    assert(!wm_shot_overdue(&s, 99999));   // nothing asked yet
    wm_shot_asked(&s, 1000);
    assert(!wm_shot_overdue(&s, 1000 + WM_SHOT_WAIT_MS - 1));
    assert(wm_shot_overdue(&s, 1000 + WM_SHOT_WAIT_MS) && !s.active);
    FcScreenshotChunk late = chunk(10, false);
    assert(!wm_shot_chunk(&s, &late, &status));   // too late: dropped
}

int main(void)
{
    assert(WM_SHOT_PIECES == 4);
    test_begin_checks();
    test_chunks();
    test_overdue();
    printf("test_wm_shot: all passed\n");
    return 0;
}
