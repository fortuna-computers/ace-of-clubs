// The game library's backend in a window (game_backend.h), over the window
// manager's client library. Board only: the host tests use test/fake_backend.c.
#include "game_backend.h"

#include <errno.h>
#include <time.h>

static int win = -1;

// The WM is gone (or dropped us): the game sees EPIPE.
static int gone(int r)
{
    if (r < 0 && errno == ECONNRESET)
        errno = EPIPE;
    return r;
}

int gb_open(const char *title, int w, int h)
{
    if (wm_connect() < 0)
        return -1;
    wm_window_spec spec = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = w, .h = h,
                            .background = 0, .motion = true, .fixed = true, .title = title };
    win = wm_window_create(&spec);
    if (win < 0) {
        int err = errno;
        wm_disconnect();
        errno = err;
        return -1;
    }
    return 0;
}

void gb_close(void)
{
    if (win >= 0)
        wm_window_destroy(win);
    win = -1;
    wm_disconnect();
}

int gb_draw(const uint8_t *bytes, size_t n)
{
    return gone(wm_draw(win, bytes, n));
}

int gb_image_alloc(void)
{
    return gone(wm_image_alloc());
}

int gb_image_free(int slot)
{
    return gone(wm_image_free(slot));
}

int gb_upload(int slot, const void *fvb, size_t n)
{
    return gone(wm_upload(slot, fvb, n));
}

int gb_event_next(wm_event *ev, int timeout_ms)
{
    return gone(wm_event_next(ev, timeout_ms));
}

int64_t gb_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
