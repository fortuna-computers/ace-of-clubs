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
static bool have_wm;        // the window backend is connected (the way back)
static bool toggle = true;  // Ctrl+Enter switches window / full screen
static bool pending_release; // the loop owes the game the KEY_UPs of the old place
static bool pending_expose;  // ... and an EXPOSE (a way back gets LOST instead)
static bool swallow_up;     // the Enter KEY_UP of a Ctrl+Enter is not delivered
static int fps = 60;
static int64_t start_us;
static gclock loop_clock;
static gfps frames;
static gpace pace;

// The window's title: the game's, then how to go full screen (16.35), unless
// the game turned the Ctrl+Enter switch off. A long title gives way to the hint.
static const char *window_title(const char *title)
{
    enum { TITLE_MAX = 63 };       // WM_TITLE_MAX (wm_proto.h), bytes
    static const char hint[] = " (Ctrl+Enter for full screen)";
    static char buf[TITLE_MAX + 1];
    int room = toggle ? TITLE_MAX - (int)(sizeof hint - 1) : TITLE_MAX;
    snprintf(buf, sizeof buf, "%.*s%s", room, title, toggle ? hint : "");
    return buf;
}

// Full screen: borrow the card from the WM when one runs, else open it
// directly. The window is created even so: it is where the game returns
// (9.17e2). On failure nothing stays open.
static int open_fullscreen(const char *title)
{
    int err;
    gb_select(&gb_window);
    if (gb_open(window_title(title), GAME_W, GAME_H) < 0) {
        if (errno != ENOENT)
            return -1;
        gb_select(&gb_card);       // no WM: the card alone
        if (gb_open(title, GAME_W, GAME_H) < 0)
            return -1;
        return 0;
    }
    have_wm = true;
    if (gb_lend(true, true) < 0) {
        err = errno;
        fprintf(stderr, "game: the WM wouldn't lend the card: %s\n", strerror(err));
        goto undo_window;
    }
    lent = true;
    gb_select(&gb_card);
    if (gb_open(title, GAME_W, GAME_H) < 0) {
        err = errno;
        gb_select(&gb_window);
        gb_lend(false, false);
        lent = false;
        goto undo_window;
    }
    return 0;
undo_window:
    gb_select(&gb_window);
    gb_close();
    have_wm = false;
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
        if (gb_open(window_title(title), GAME_W, GAME_H) < 0)
            return -1;
        have_wm = true;
        fullscreen = false;
    }
    opened = true;
    pending_release = pending_expose = false;
    swallow_up = false;
    gin_reset();
    start_us = gb_now_us();
    gfps_init(&frames, start_us);
    gaudio_open();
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
    gaudio_close();
    gdraw_reset();
    gimg_free_all();
    gb_close();                    // the card first: fds closed before the WM is told
    if (lent) {
        gb_select(&gb_window);
        gb_lend(false, false);
        gb_close();                // the window and the connection
        lent = false;
    }
    have_wm = false;
    fullscreen = false;
    opened = false;
    gb_card_pointer(false);        // the card is closed: this only restores the default (hidden)
}

void game_pointer(bool show)
{
    // The card backend keeps it for every switch to full screen; a window
    // leaves the pointer to the WM.
    if (gb_card_pointer(show) < 0)
        fprintf(stderr, "game: the card's pointer: %s\n", strerror(errno));
}

void game_set_toggle(bool on)
{
    toggle = on;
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

// What a switch leaves behind: frame bytes of the old backend, a pending
// frame-shown, the old keys. The KEY_UPs and the EXPOSE are the loop's.
static void switched(void)
{
    gdraw_reset();
    gpace_reset(&pace);
    pending_release = true;
}

// Window -> full screen. On failure the window stays as it was.
static int enter_fullscreen(void)
{
    if (!have_wm) {
        errno = ENOENT;
        return -1;
    }
    if (gb_lend(true, false) < 0)
        return -1;
    lent = true;
    gb_select(&gb_card);
    if (gb_open("", GAME_W, GAME_H) < 0) {
        int err = errno;
        gb_select(&gb_window);
        gb_lend(false, false);
        lent = false;
        errno = err;
        return -1;
    }
    fullscreen = true;
    gimg_to_card(false);
    switched();
    pending_expose = true;          // nothing says LOST: the loop sends the EXPOSE
    fprintf(stderr, "game: full screen on\n");
    return 0;
}

// Full screen -> window: the card first, then the WM takes it back and
// recreates the window; the LOST that follows re-uploads and exposes.
static int leave_fullscreen(void)
{
    if (!lent) {
        errno = ENOENT;             // opened without a WM: no window to go back to
        return -1;
    }
    gb_close();
    gb_select(&gb_window);
    if (gb_lend(false, false) < 0) {
        // The WM is gone: take the card again and stay full screen.
        gb_select(&gb_card);
        if (gb_open("", GAME_W, GAME_H) < 0) {
            fprintf(stderr, "game: lost the card and the WM: %s\n", strerror(errno));
            gb_select(&gb_window);
            fullscreen = false;
            lent = false;
            have_wm = false;
            running = false;
            errno = ENOENT;
            return -1;
        }
        gimg_to_card(true);
        switched();
        errno = ENOENT;
        return -1;
    }
    lent = false;
    fullscreen = false;
    gimg_to_window();
    switched();
    fprintf(stderr, "game: full screen off\n");
    return 0;
}

int game_fullscreen(bool on)
{
    if (!opened) {
        errno = EINVAL;
        return -1;
    }
    if (on == fullscreen)
        return 0;
    return on ? enter_fullscreen() : leave_fullscreen();
}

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
    if (toggle && gin_is_toggle(ev)) {
        swallow_up = true;
        if (game_fullscreen(!fullscreen) < 0)
            fprintf(stderr, "game: Ctrl+Enter: %s\n", errno == ENOENT
                    ? "no window manager to go back to" : strerror(errno));
        return;
    }
    if (swallow_up && gin_is_enter_up(ev)) {
        swallow_up = false;
        return;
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
    bool paced = false;
    bool want = false;          // a step ran and its frame isn't sent yet
    running = true;
    gpace_init(&pace);
    gclock_init(&loop_clock, fps, gb_now_us());
    while (running) {
        paced = gb_paced();     // a switch may have changed the backend
        if (pending_release) {
            // After a switch: keys held in the old place are released, and
            // the game redraws everything (a switch back also gets LOST).
            pending_release = false;
            gin_release_all(deliver, &r);
            if (pending_expose) {
                pending_expose = false;
                game_event ex = { .type = GAME_EV_EXPOSE, .w = GAME_W, .h = GAME_H };
                deliver(&ex, &r);
                want = true;
            }
            if (!running)
                break;
        }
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
    if (paced && getenv("GAME_STATS") != NULL)
        fprintf(stderr, "game: frames given up %u, late events %u\n", pace.misses, pace.late);
    return 0;
}
