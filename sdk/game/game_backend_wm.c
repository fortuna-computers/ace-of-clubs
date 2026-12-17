// The game library's backend in a window (game_backend.h), over the window
// manager's client library. Board only: the host tests use test/fake_backend.c.
#include "game_backend.h"

#include <errno.h>
#include <fortuna_client.h>
#include <stdio.h>

WM_GUI_PROGRAM();   // File Manager runs a game without a terminal (9.22)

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
                            .background = 0, .motion = true, .fixed = true,
                            .double_buffer = true, .frames = true, .title = title };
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

// Each frame ends with a swap of the window's back buffer; the card answers
// with a "frame shown" event (WM_EV_FRAME) that paces the loop.
static int w_frame_end(void)
{
    uint8_t b[8];
    int n = fc_swap_window(b, sizeof b, (uint16_t)win);
    if (n < 0) {
        errno = EMSGSIZE;
        return -1;
    }
    return gone(wm_draw(win, b, (size_t)n));
}

// The loop sees the card's FRAME_SHOWN (as in full screen) for WM_EV_FRAME.
// An ENOMEM about the window means the back buffer didn't fit: logged once;
// the window stays single-buffered (it flickers) and the swap still paces.
static int w_event_next(wm_event *ev, int timeout_ms)
{
    int r = gone(wm_event_next(ev, timeout_ms));
    if (r != 1)
        return r;
    if (ev->type == WM_EV_FRAME) {
        *ev = (wm_event){ .type = WM_EV_CARD, .window = ev->window,
                          .card = { .type = FC_EV_FRAME_SHOWN } };
    } else if (ev->type == WM_EV_ERROR && ev->error.err == ENOMEM && ev->window == win) {
        static bool logged;
        if (!logged)
            fprintf(stderr, "game: no card memory for a back buffer: the window flickers\n");
        logged = true;
        return 0;
    }
    return 1;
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
    .open = w_open, .close = w_close, .draw = w_draw, .frame_end = w_frame_end,
    .image_alloc = w_image_alloc, .image_free = w_image_free, .upload = w_upload,
    .event_next = w_event_next, .paced = true,
};
