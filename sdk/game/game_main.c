// The game's life (task 9.17a): open and close, and the fixed-step loop.
// Each iteration runs the steps that are due (at most GCLOCK_MAX_STEPS),
// draws and sends a frame if any step ran, then waits for events until the
// next step is due; events are delivered before the next update.
#include "game_internal.h"

#include <errno.h>
#include <stdio.h>

static bool opened;
static bool running;
static int fps = 60;
static int64_t start_us;
static gclock loop_clock;
static gfps frames;

int game_open(const char *title, unsigned flags)
{
    (void)flags;
    if (opened) {
        errno = EISCONN;
        return -1;
    }
    if (gb_open(title, GAME_W, GAME_H) < 0)
        return -1;
    opened = true;
    gin_reset();
    start_us = gb_now_us();
    gfps_init(&frames, start_us);
    return 0;
}

void game_close(void)
{
    if (!opened)
        return;
    gdraw_reset();
    gimg_free_all();
    gb_close();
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
    if (ev->type == WM_EV_LOST) {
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
    running = true;
    gclock_init(&loop_clock, fps, gb_now_us());
    while (running) {
        int steps = gclock_advance(&loop_clock, gb_now_us());
        for (int i = 0; i < steps && running; i++) {
            if (cb->update)
                cb->update(user);
        }
        if (steps > 0 && running) {
            if (cb->draw)
                cb->draw(user);
            if (gdraw_flush() < 0)
                return -1;
            gfps_frame(&frames, gb_now_us());
        }
        if (!running)
            break;
        int64_t wait = gclock_wait_us(&loop_clock);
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
