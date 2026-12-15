// The game library's backend in a window (game_backend.h), over the window
// manager's client library. Board only: the host tests use test/fake_backend.c.
#include "game_backend.h"

#include <errno.h>

static int win = -1;

// The WM is gone (or dropped us): the game sees EPIPE.
static int gone(int r)
{
    if (r < 0 && errno == ECONNRESET)
        errno = EPIPE;
    return r;
}

static int w_open(const char *title, int w, int h)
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

static void w_close(void)
{
    if (win >= 0)
        wm_window_destroy(win);
    win = -1;
    wm_disconnect();
}

static int w_draw(const uint8_t *bytes, size_t n)
{
    return gone(wm_draw(win, bytes, n));
}

static int w_image_alloc(void)
{
    return gone(wm_image_alloc());
}

static int w_image_free(int slot)
{
    return gone(wm_image_free(slot));
}

static int w_upload(int slot, const void *fvb, size_t n)
{
    return gone(wm_upload(slot, fvb, n));
}

static int w_event_next(wm_event *ev, int timeout_ms)
{
    return gone(wm_event_next(ev, timeout_ms));
}

// Lend the card to this game (wm_fullscreen): with wait_focus, wait for the
// window's focus first (the WM refuses a window that doesn't have it), 1 s
// at most; other events seen meanwhile are dropped (the game isn't running yet).
int gb_lend(bool on, bool wait_focus)
{
    if (on && wait_focus) {
        int64_t end = gb_now_us() + 1000000;
        for (;;) {
            int64_t left = end - gb_now_us();
            wm_event ev;
            if (left <= 0 || wm_event_next(&ev, (int)(left / 1000)) <= 0)
                break;
            if (ev.type == WM_EV_FOCUS && ev.focus_in)
                break;
        }
    }
    return gone(wm_fullscreen(win, on));
}

const gbackend gb_window = {
    .open = w_open, .close = w_close, .draw = w_draw, .frame_end = NULL,
    .image_alloc = w_image_alloc, .image_free = w_image_free, .upload = w_upload,
    .event_next = w_event_next, .paced = false,
};
