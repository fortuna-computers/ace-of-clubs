// The game's life (task 9.17a): open and close, and the fixed-step loop.
// Each iteration runs the steps that are due (at most GCLOCK_MAX_STEPS),
// draws and sends a frame if any step ran, then waits for events until the
// next step is due; events are delivered before the next update.
#include "game_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool opened;
static bool running;
static bool fullscreen;     // the card backend is selected
static bool lent;           // the WM has lent us the card (undo at close)
static int fps = 60;
static int64_t start_us;
static gclock loop_clock;
static gfps frames;
static gpace pace;

// Full screen: borrow the card from the WM when one runs, else open it
// directly. The window is created even so: it is where the game returns
// (9.17e2). On failure nothing stays open.
static int open_fullscreen(const char *title)
{
    int err;
    gb_select(&gb_window);
    if (gb_open(title, GAME_W, GAME_H) < 0) {
        if (errno != ENOENT)
            return -1;
        gb_select(&gb_card);       // no WM: the card alone
        if (gb_open(title, GAME_W, GAME_H) < 0)
            return -1;
        return 0;
    }
    if (gb_lend(true) < 0) {
        err = errno;
        fprintf(stderr, "game: the WM wouldn't lend the card: %s\n", strerror(err));
        goto undo_window;
    }
    lent = true;
    gb_select(&gb_card);
    if (gb_open(title, GAME_W, GAME_H) < 0) {
        err = errno;
        gb_select(&gb_window);
        gb_lend(false);
        lent = false;
        goto undo_window;
    }
    return 0;
undo_window:
    gb_select(&gb_window);
    gb_close();
    errno = err;
    return -1;
}

int game_open(const char *title, unsigned flags)
{
    if (opened) {
        errno = EISCONN;
        return -1;
    }
    if (flags & ~(unsigned)GAME_FULLSCREEN) {
        errno = EINVAL;
        return -1;
    }
    if (flags & GAME_FULLSCREEN) {
        if (open_fullscreen(title) < 0)
            return -1;
        fullscreen = true;
    } else {
        gb_select(&gb_window);
        if (gb_open(title, GAME_W, GAME_H) < 0)
            return -1;
        fullscreen = false;
    }
    opened = true;
    gin_reset();
    start_us = gb_now_us();
    gfps_init(&frames, start_us);
    return 0;
}

bool game_is_fullscreen(void)
{
    return opened && fullscreen;
}

void game_close(void)
{
    if (!opened)
        return;
    gdraw_reset();
    gimg_free_all();
    gb_close();                    // the card first: fds closed before the WM is told
    if (lent) {
        gb_select(&gb_window);
        gb_lend(false);
        gb_close();                // the window and the connection
        lent = false;
    }
    fullscreen = false;
    opened = false;
}

void game_quit(void)
{
    running = false;
}

void game_set_fps(int f)
{
    if (f < 1 || f > 60) {
        fprintf(stderr, "game: fps %d ignored (1-60)\n", f);
        return;
    }
    fps = f;
    gclock_set_fps(&loop_clock, f);
}

int game_fps(void)
{
    return gfps_get(&frames, gb_now_us());
}

uint32_t game_ticks(void)
{
    return (uint32_t)((gb_now_us() - start_us) / 1000);
}

bool game_key_down(uint8_t key)
{
    return gin_key_down(key);
}

typedef struct {
    const game_callbacks *cb;
    void *user;
} run_ctx;

static void deliver(const game_event *ev, void *ctx)
{
    run_ctx *r = ctx;
    if (r->cb->event)
        r->cb->event(ev, r->user);
    else if (ev->type == GAME_EV_QUIT)
        running = false;
}

// One WM event: LOST is handled here (images again, then the whole area
// exposed); the rest goes through game_input.c.
static void handle(const wm_event *ev, run_ctx *r)
{
    if (fullscreen && gin_is_escape(ev)) {
        // The WM sees no keys while it has lent the card: this is the way out.
        fprintf(stderr, "game: Ctrl+Alt+Backspace: leaving\n");
        game_close();
        exit(1);
    }
    if (ev->type == WM_EV_CARD && ev->card.type == FC_EV_FRAME_SHOWN) {
        gpace_shown(&pace);
        return;
    }
    if (ev->type == WM_EV_LOST) {
        gpace_reset(&pace);
        gimg_reupload();
        game_event ex = { .type = GAME_EV_EXPOSE, .w = GAME_W, .h = GAME_H };
        deliver(&ex, r);
        return;
    }
    gin_translate(ev, deliver, r);
}

int game_run(const game_callbacks *cb, void *user)
{
    if (!opened || cb == NULL) {
        errno = EINVAL;
        return -1;
    }
    run_ctx r = { cb, user };
    bool paced = gb_paced();
    bool want = false;          // a step ran and its frame isn't sent yet
    running = true;
    gpace_init(&pace);
    gclock_init(&loop_clock, fps, gb_now_us());
    while (running) {
        int64_t now = gb_now_us();
        int steps = gclock_advance(&loop_clock, now);
        for (int i = 0; i < steps && running; i++) {
            if (cb->update)
                cb->update(user);
        }
        if (steps > 0)
            want = true;
        if (want && running && (!paced || gpace_ready(&pace, now))) {
            if (cb->draw)
                cb->draw(user);
            if (gdraw_flush() < 0 || gb_frame_end() < 0)
                return -1;
            if (paced)
                gpace_sent(&pace, gb_now_us());
            gfps_frame(&frames, gb_now_us());
            want = false;
        }
        if (!running)
            break;
        int64_t wait = gclock_wait_us(&loop_clock);
        if (want) {
            // A frame waits for the last one to be shown: wake up for its
            // event, or when it is given up.
            int64_t give_up = gpace_wait_us(&pace, now);
            if (give_up >= 0 && give_up < wait)
                wait = give_up;
        }
        int timeout = wait > 0 ? (int)((wait + 999) / 1000) : 0;
        wm_event ev;
        int got = gb_event_next(&ev, timeout);
        while (got == 1) {
            handle(&ev, &r);
            got = running ? gb_event_next(&ev, 0) : 0;
        }
        if (got < 0) {
            int err = errno;
            fprintf(stderr, "game: events failed: errno %d\n", err);
            errno = err;
            return -1;
        }
    }
    return 0;
}
