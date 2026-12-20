// Host unit tests for the game library (sdk/game, task 9.17a), against the
// fake backend (fake_backend.h). Run with `make test` in kernel/.
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <ace/gpu.h>
#include <fortuna_client.h>

#include "fake_backend.h"
#include "game_internal.h"

static int checks, failures;

#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

static void open_game(void)
{
    fake_reset();
    CHECK(game_open("test", 0) == 0);
}

// ---- Clock --------------------------------------------------------------

static void test_clock(void)
{
    gclock c;
    gclock_init(&c, 60, 0);
    CHECK(c.step_us == 16666);
    CHECK(gclock_advance(&c, 0) == 1);                 // the first step at once
    CHECK(gclock_advance(&c, 0) == 0);                 // no time: no step (no draw)
    CHECK(gclock_wait_us(&c) == 16666);
    CHECK(gclock_advance(&c, 3 * 16666) == 3);
    CHECK(gclock_advance(&c, 13 * 16666 + 100) == 4); // 10 steps' time: 4, the rest dropped
    CHECK(gclock_wait_us(&c) == 16666 - 100);
    CHECK(gclock_advance(&c, 13 * 16666 + 200) == 0);

    gfps f;
    gfps_init(&f, 0);
    for (int i = 0; i < 30; i++)
        gfps_frame(&f, i * 33333);
    CHECK(gfps_get(&f, 999999) == 0);                  // no whole second yet
    CHECK(gfps_get(&f, 1000000) == 30);
    CHECK(gfps_get(&f, 3500000) == 0);                 // a second without frames
}

static void test_set_fps(void)
{
    open_game();
    game_set_fps(0);
    game_set_fps(61);
    int updates = 0;
    // 60 fps still: 1 s of fake time is 60 steps.
    gclock c;
    gclock_init(&c, 60, 0);
    for (int64_t t = 0; t < 1000000; t += 1000)
        updates += gclock_advance(&c, t);
    CHECK(updates == 60);
    game_close();
}

// ---- Input --------------------------------------------------------------

static game_event got[300];
static int ngot;

static void collect(const game_event *ev, void *ctx)
{
    (void)ctx;
    if (ngot < 300)
        got[ngot++] = *ev;
}

static wm_event key(uint8_t hid, uint32_t ch, bool pressed, uint8_t mods)
{
    wm_event ev = { .type = WM_EV_CARD, .window = 1 };
    ev.card.type = FC_EV_KEYBOARD;
    ev.card.pressed = pressed;
    ev.card.modifiers = mods;
    ev.card.key.hid = hid;
    ev.card.key.ch = ch;
    return ev;
}

static void test_input(void)
{
    gin_reset();
    ngot = 0;
    wm_event ev = key(GAME_KEY_A, 'a', true, GAME_MOD_SHIFT | GAME_MOD_CTRL);
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 1 && got[0].type == GAME_EV_KEY_DOWN && got[0].key == GAME_KEY_A);
    CHECK(strcmp(got[0].ch, "a") == 0 && got[0].mods == 3);
    CHECK(gin_key_down(GAME_KEY_A));
    ev = key(GAME_KEY_A, 'a', false, 0);
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 2 && got[1].type == GAME_EV_KEY_UP && !gin_key_down(GAME_KEY_A));

    ev = key(0x34, 0xE9, true, 0);   // é: two bytes of UTF-8
    gin_translate(&ev, collect, NULL);
    CHECK(strcmp(got[2].ch, "\xC3\xA9") == 0);
    ev = key(GAME_KEY_LEFT, 0, true, 0);
    gin_translate(&ev, collect, NULL);
    CHECK(got[3].ch[0] == '\0');

    // Focus loss: an UP for each held key (0x34 and LEFT), then FOCUS.
    ngot = 0;
    ev = (wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = false };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 3);
    CHECK(got[0].type == GAME_EV_KEY_UP && got[0].key == 0x34);
    CHECK(got[1].type == GAME_EV_KEY_UP && got[1].key == GAME_KEY_LEFT);
    CHECK(got[2].type == GAME_EV_FOCUS && !got[2].focus);
    CHECK(!gin_key_down(0x34) && !gin_key_down(GAME_KEY_LEFT));

    // Mouse: coordinates pass through; the wheel is one event per notch.
    ngot = 0;
    ev = (wm_event){ .type = WM_EV_CARD, .window = 1 };
    ev.card.type = FC_EV_MOUSE_BUTTON;
    ev.card.pressed = true;
    ev.card.mouse_button = (FcMouseButton){ .button = FC_BUTTON_RIGHT, .x = 17, .y = 230 };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 1 && got[0].type == GAME_EV_MOUSE_DOWN && got[0].button == 1);
    CHECK(got[0].x == 17 && got[0].y == 230);
    ev.card.mouse_button.button = FC_BUTTON_WHEEL_DOWN;
    gin_translate(&ev, collect, NULL);
    ev.card.pressed = false;
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 2 && got[1].type == GAME_EV_WHEEL && got[1].button == -1);
    ev.card.type = FC_EV_MOUSE_MOTION;
    ev.card.mouse_motion = (FcMouseMotion){ .x = -3, .y = 400 };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 3 && got[2].type == GAME_EV_MOUSE_MOVE && got[2].x == -3 && got[2].y == 400);
    ev.card.type = FC_EV_EXPOSE;
    ev.card.expose = (FcExpose){ .x = 1, .y = 2, .w = 30, .h = 40 };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 4 && got[3].type == GAME_EV_EXPOSE && got[3].w == 30 && got[3].h == 40);
    ev = (wm_event){ .type = WM_EV_CLOSE_REQUESTED, .window = 1 };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 5 && got[4].type == GAME_EV_QUIT);
    ev = (wm_event){ .type = WM_EV_GEOMETRY, .window = 1 };
    gin_translate(&ev, collect, NULL);
    CHECK(ngot == 5);
}

// ---- Drawing ------------------------------------------------------------

static bool drawn_is(const uint8_t *want, size_t n)
{
    size_t have;
    const uint8_t *p = fake_drawn(&have);
    return have == n && memcmp(p, want, n) == 0;
}

static uint8_t fvb16[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };

static void test_draw(void)
{
    open_game();
    uint8_t want[64];
    game_rect(1, -2, 30, 40, 5, true);
    CHECK(fake_batches() == 0);   // queued, not sent
    CHECK(game_flush() == 0 && fake_batches() == 1);
    int n = fc_rect(want, sizeof want, 1, -2, 30, 40, 5, true);
    CHECK(drawn_is(want, (size_t)n));
    CHECK(game_flush() == 0 && fake_batches() == 1);   // nothing queued: no batch

    fake_reset();
    game_clear(3);
    game_line(0, 0, 319, 239, 7);
    game_text(4, 5, 1, 15, GAME_TRANSPARENT, "hi");
    game_circle(10, 10, 4, 2, false);
    int xy[] = { 0, 0, 10, 0, 5, 8 };
    game_poly(xy, 3, 9, true);
    game_flush();
    size_t k = 0;
    k += (size_t)fc_clear(want + k, sizeof want - k, 3);
    k += (size_t)fc_line(want + k, sizeof want - k, 0, 0, 319, 239, 7);
    k += (size_t)fc_text(want + k, sizeof want - k, 4, 5, 1, 15, FC_TRANSPARENT, "hi", 2);
    k += (size_t)fc_circle(want + k, sizeof want - k, 10, 10, 4, 2, false);
    FcPoint pts[] = { { 0, 0 }, { 10, 0 }, { 5, 8 } };
    k += (size_t)fc_polyline(want + k, sizeof want - k, pts, 3, 9, true);
    CHECK(drawn_is(want, k) && fake_batches() == 1);

    // A frame past WM_BATCH_MAX goes in two batches.
    fake_reset();
    for (int i = 0; i < WM_BATCH_MAX / 11 + 10; i++)
        game_rect(i, 0, 1, 1, 1, false);
    game_flush();
    size_t total;
    fake_drawn(&total);
    CHECK(fake_batches() == 2 && total == (size_t)(WM_BATCH_MAX / 11 + 10) * 11);

    // Images draw the handle's slot; sw 0 sends no sub-region.
    fake_reset();
    int a = game_image_upload(fvb16, sizeof fvb16);
    int b = game_image_upload(fvb16, sizeof fvb16);
    game_image_free(a);
    int c = game_image_upload(fvb16, sizeof fvb16);   // reuses handle a's entry and slot 0
    CHECK(a == 1 && b == 2 && c == 1);
    game_image(3, 4, b);
    game_image_ex(3, 4, b, 0, 0, 0, 0, GAME_FLIP_H | GAME_ROT_180);
    game_image_ex(3, 4, b, 16, 0, 16, 16, 0);
    game_image(0, 0, 99);   // unknown: nothing
    game_flush();
    k = (size_t)fc_image(want, sizeof want, 3, 4, 1);
    FcImageOptions o1 = { .flip_h = true, .rotation = FC_ROTATE_180 };
    k += (size_t)fc_image_advanced(want + k, sizeof want - k, 3, 4, 1, &o1);
    FcImageOptions o2 = { .region = true, .rx = 16, .rw = 16, .rh = 16 };
    k += (size_t)fc_image_advanced(want + k, sizeof want - k, 3, 4, 1, &o2);
    CHECK(drawn_is(want, k));
    CHECK(k == 7 + 8 + 16);

    fake_reset();
    CHECK(game_scroll(0, 8, 3) == 0 && game_flush() == 0);
    uint8_t sc[8];
    int sn = fc_scroll(sc, sizeof sc, 0, 8, 3);
    CHECK(sn == 6 && drawn_is(sc, (size_t)sn));
    game_close();
    CHECK(fake_slots_live() == 0);
}

// ---- Images -------------------------------------------------------------

static void test_images(void)
{
    open_game();
    uint8_t bad[sizeof fvb16];
    memcpy(bad, fvb16, sizeof bad);
    bad[0] = 'X';
    errno = 0;
    CHECK(game_image_upload(bad, sizeof bad) == -1 && errno == EINVAL);
    CHECK(fake_slots_live() == 0);
    errno = 0;
    CHECK(game_image_upload(fvb16, 5) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(game_image_load("/nonexistent/x.fvb") == -1 && errno == ENOENT);

    uint8_t wide[9 + 20 * 3] = { 'F', 'B', 1, 40, 0, 3, 0, 0, 0 };
    int a = game_image_upload(fvb16, sizeof fvb16);
    int b = game_image_upload(wide, sizeof wide);
    int c = game_image_upload(fvb16, sizeof fvb16);
    int w = 0, h = 0;
    CHECK(game_image_size(b, &w, &h) == 0 && w == 40 && h == 3);
    errno = 0;
    CHECK(game_image_size(7, &w, &h) == -1 && errno == EBADF);
    CHECK(fake_slots_live() == 3);
    game_image_free(c);
    CHECK(fake_slots_live() == 2);
    errno = 0;
    CHECK(game_image_size(c, &w, &h) == -1 && errno == EBADF);

    // LOST: each live image again into its own slot, then a whole EXPOSE.
    CHECK(fake_uploads(0) == 1 && fake_uploads(1) == 1 && fake_uploads(2) == 1);
    fake_push(&(wm_event){ .type = WM_EV_LOST });
    fake_push(&(wm_event){ .type = WM_EV_CLOSE_REQUESTED, .window = 1 });
    ngot = 0;
    game_callbacks cb = { .event = collect };
    // collect never quits: stop the loop from the QUIT event.
    cb.event = NULL;
    CHECK(game_run(&cb, NULL) == 0);   // QUIT with no event callback ends it
    CHECK(fake_uploads(0) == 2 && fake_uploads(1) == 2 && fake_uploads(2) == 1);
    (void)a;
    game_close();
    CHECK(fake_slots_live() == 0);
}

// ---- The loop -----------------------------------------------------------

typedef struct {
    int updates, draws, events;
    int quit_after;
    game_event_type last;
} counts;

static void on_update(void *user)
{
    counts *c = user;
    if (++c->updates == c->quit_after)
        game_quit();
}

static void on_draw(void *user)
{
    counts *c = user;
    c->draws++;
    game_clear(0);
}

static void on_event(const game_event *ev, void *user)
{
    counts *c = user;
    c->events++;
    c->last = ev->type;
    if (ev->type == GAME_EV_EXPOSE) {
        // The game sees the LOST expose before the next update.
        CHECK(ev->w == GAME_W && ev->h == GAME_H);
    }
}

static void test_loop(void)
{
    open_game();
    counts c = { .quit_after = 120 };
    game_callbacks cb = { on_update, on_draw, on_event };
    CHECK(game_run(&cb, &c) == 0);
    CHECK(c.updates == 120);
    CHECK(c.draws >= 119 && c.draws <= 120);
    CHECK(game_fps() >= 59 && game_fps() <= 61);
    CHECK(game_ticks() >= 1980 && game_ticks() <= 2010);

    // An event comes between steps, before the next update.
    c = (counts){ .quit_after = 3 };
    fake_push(&(wm_event){ .type = WM_EV_LOST });
    CHECK(game_run(&cb, &c) == 0 && c.events == 1 && c.last == GAME_EV_EXPOSE);

    // The WM gone: -1/EPIPE.
    c = (counts){ .quit_after = 1000 };
    fake_fail_events(EPIPE);
    errno = 0;
    CHECK(game_run(&cb, &c) == -1 && errno == EPIPE);
    game_close();

    errno = 0;
    CHECK(game_run(&cb, &c) == -1 && errno == EINVAL);   // not open
    CHECK(game_open("a", 0) == 0);
    errno = 0;
    CHECK(game_open("b", 0) == -1 && errno == EISCONN);
    game_close();
}

// ---- Pacing -------------------------------------------------------------

static void test_pace(void)
{
    gpace p;
    gpace_init(&p);
    CHECK(gpace_ready(&p, 0));
    CHECK(gpace_wait_us(&p, 0) == -1);
    gpace_sent(&p, 1000);
    CHECK(!gpace_ready(&p, 1000));                     // a frame in flight blocks the next
    CHECK(gpace_wait_us(&p, 1000) == GPACE_TIMEOUT_US);
    CHECK(!gpace_ready(&p, 1000 + GPACE_TIMEOUT_US - 1));
    gpace_shown(&p);
    CHECK(gpace_ready(&p, 2000));                      // "frame shown" releases it
    CHECK(p.late == 0);
    gpace_shown(&p);                                   // a stray one changes nothing
    CHECK(gpace_ready(&p, 2000));
    CHECK(p.late == 1);                                // but is counted
    gpace_sent(&p, 5000);
    CHECK(gpace_ready(&p, 5000 + GPACE_TIMEOUT_US));   // 100 ms without one releases it
    CHECK(p.misses == 1);
    gpace_sent(&p, 9000);
    gpace_reset(&p);
    CHECK(gpace_ready(&p, 9000));
}

// ---- The card backend (full screen) over a socket standing for the gpu fd

static int card_peer = -1;      // the test's end: card events in, commands out
static int card_open_err;       // ace_gpu_open fails with this
static uint8_t canned[256];     // events written to the card's end when the game opens it
static size_t canned_n;

int ace_gpu_open(int flags)
{
    CHECK(flags == ACE_GPU_EVENTS);
    if (card_open_err) {
        errno = card_open_err;
        return -1;
    }
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    card_peer = sv[0];
    CHECK(write(card_peer, canned, canned_n) == (ssize_t)canned_n);
    canned_n = 0;
    return sv[1];
}

// The commands the game wrote, read from the card's end.
static uint8_t wire[8192];
static size_t wire_n;
static size_t wire_seen;        // swaps up to here were answered (card_answer_swaps)

static void card_drain(void)
{
    for (;;) {
        struct pollfd p = { .fd = card_peer, .events = POLLIN };
        if (card_peer < 0 || poll(&p, 1, 0) != 1)
            return;
        ssize_t n = read(card_peer, wire + wire_n, sizeof wire - wire_n);
        if (n <= 0)
            return;
        wire_n += (size_t)n;
    }
}

static int count_byte(uint8_t b)
{
    int n = 0;
    for (size_t i = 0; i < wire_n; i++)
        n += wire[i] == b;
    return n;
}

static bool wire_has(const uint8_t *bytes, size_t n)
{
    return wire_n >= n && memmem(wire, wire_n, bytes, n) != NULL;
}

static void card_send(const uint8_t *b, size_t n)
{
    if (card_peer < 0) {
        memcpy(canned + canned_n, b, n);
        canned_n += n;
    } else {
        CHECK(write(card_peer, b, n) == (ssize_t)n);
    }
}

static void card_info(int proto, int mode, int res)
{
    uint8_t e[22] = { FC_EV_INFO, 0, (uint8_t)proto, (uint8_t)(mode << 4 | res) };
    card_send(e, sizeof e);
}

static void card_frame_shown(void)
{
    uint8_t e[6] = { FC_EV_FRAME_SHOWN, 0, 0, 0, 1, 0 };
    card_send(e, sizeof e);
}

// A game_open(GAME_FULLSCREEN) with the card's two answers to the open's
// queries scripted: protocol, then the mode the card reports after the switch.
static int open_full(int proto, int mode, int res)
{
    fake_reset();
    wire_n = wire_seen = 0;
    card_peer = -1;
    canned_n = 0;
    card_info(proto, FC_MODE_TERMINAL, 0);
    card_info(proto, mode, res);
    return game_open("test", GAME_FULLSCREEN);
}

static int open_ready(void)
{
    return open_full(6, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
}

static void close_peer(void)
{
    if (card_peer >= 0)
        close(card_peer);
    card_peer = -1;
}

static void test_card_open(void)
{
    uint8_t mode[16], on[8];
    size_t mode_n = (size_t)fc_mode_switch(mode, sizeof mode, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
    size_t on_n = (size_t)fc_frame_events(on, sizeof on, 0, true);

    CHECK(open_ready() == 0);
    CHECK(game_is_fullscreen());
    CHECK(fake_opens() == 1 && fake_lent());            // the window is the way back; the card is lent
    card_drain();
    CHECK(wire_n == 1 + mode_n + on_n + 1 + 2);         // info, mode switch, frame events, info, hide pointer
    CHECK(wire[0] == 0x00 && memcmp(wire + 1, mode, mode_n) == 0
          && memcmp(wire + 1 + mode_n, on, on_n) == 0 && wire[wire_n - 3] == 0x00
          && wire[wire_n - 2] == 0xF2 && wire[wire_n - 1] == 0);
    errno = 0;
    CHECK(game_open("again", GAME_FULLSCREEN) == -1 && errno == EISCONN);
    game_close();
    CHECK(!game_is_fullscreen() && !fake_lent() && fake_closes() == 1);
    card_drain();
    uint8_t off[8];
    size_t off_n = (size_t)fc_frame_events(off, sizeof off, 0, false);
    CHECK(wire_has(off, off_n));                        // frame events off before the fd closes
    close_peer();

    errno = 0;
    CHECK(open_full(4, FC_MODE_DOUBLE, FC_RESOLUTION_320X240) == -1 && errno == ENODEV);   // too old
    CHECK(!game_is_fullscreen() && !fake_lent() && fake_closes() == 1);   // window closed again
    close_peer();
    errno = 0;
    CHECK(open_full(6, FC_MODE_SINGLE, FC_RESOLUTION_640X480) == -1 && errno == ENOMEM);   // refused
    CHECK(!fake_lent() && fake_closes() == 1);
    close_peer();
    errno = 0;
    CHECK(open_full(6, FC_MODE_DOUBLE, FC_RESOLUTION_320X240) == 0);
    game_close();
    close_peer();

    // The WM refuses to lend (EPERM): game_open fails and nothing stays open.
    fake_reset();
    fake_fail_lend(EPERM);
    errno = 0;
    CHECK(game_open("t", GAME_FULLSCREEN) == -1 && errno == EPERM && fake_closes() == 1);
    // No card for the game: ENODEV, the lend undone.
    fake_reset();
    card_open_err = ENODEV;
    errno = 0;
    CHECK(game_open("t", GAME_FULLSCREEN) == -1 && errno == ENODEV);
    CHECK(!fake_lent() && fake_closes() == 1);
    card_open_err = 0;
    // No WM at all: the card alone, no lending.
    fake_reset();
    fake_fail_open(ENOENT);
    wire_n = 0;
    card_peer = -1;
    canned_n = 0;
    card_info(6, FC_MODE_TERMINAL, 0);
    card_info(6, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
    CHECK(game_open("t", GAME_FULLSCREEN) == 0 && game_is_fullscreen() && !fake_lent());
    game_close();
    CHECK(!game_is_fullscreen() && fake_closes() == 0);
    close_peer();
    fake_fail_open(0);
    errno = 0;
    CHECK(game_open("t", 2) == -1 && errno == EINVAL);  // unknown flag
}

// game_pointer (16.63, 18.17.1): hidden by default, shown on request, sent while
// open, shown again at close; game_close restores the default.
static void test_card_pointer(void)
{
    const uint8_t hide[] = { 0xF2, 0 }, show[] = { 0xF2, 1 };
    CHECK(open_ready() == 0);                           // default: hidden at open
    card_drain();
    CHECK(wire_has(hide, 2) && !wire_has(show, 2));
    wire_n = 0;
    game_pointer(true);
    card_drain();
    CHECK(wire_n == 2 && memcmp(wire, show, 2) == 0);
    wire_n = 0;
    game_pointer(false);
    card_drain();
    CHECK(wire_n == 2 && memcmp(wire, hide, 2) == 0);
    wire_n = 0;
    game_close();
    card_drain();
    CHECK(wire_has(show, 2));                           // shown again before the card goes back
    close_peer();

    game_pointer(true);                                 // before the open: remembered
    CHECK(open_ready() == 0);
    card_drain();
    CHECK(!wire_has(hide, 2));
    wire_n = 0;
    game_close();
    card_drain();
    CHECK(!wire_has(show, 2));                          // it was never hidden
    close_peer();

    CHECK(open_ready() == 0);                           // game_close restored the default
    card_drain();
    CHECK(wire_has(hide, 2));
    game_close();
    close_peer();
}

static void test_card_slots(void)
{
    CHECK(open_ready() == 0);
    uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 0, 0 };
    int a = game_image_upload(fvb, sizeof fvb);
    int b = game_image_upload(fvb, sizeof fvb);
    CHECK(a == 1 && b == 2);
    card_drain();
    uint8_t up[256];
    int n0 = fc_upload_image(up, sizeof up, 0, fvb, sizeof fvb);
    int n1 = fc_upload_image(up + n0, sizeof up - (size_t)n0, 1, fvb, sizeof fvb);
    CHECK(wire_has(up, (size_t)(n0 + n1)));             // slots 0 then 1: lowest free first
    size_t before = wire_n;
    game_image_free(a);
    int c = game_image_upload(fvb, sizeof fvb);
    CHECK(c == 1);                                      // the library's handle is reused too
    card_drain();
    uint8_t del[8];
    int dn = fc_delete_image(del, sizeof del, 0);
    CHECK(wire_n > before && memmem(wire + before, wire_n - before, del, (size_t)dn) != NULL);
    CHECK(memmem(wire + before, wire_n - before, up, (size_t)n0) != NULL);   // slot 0 again
    game_close();
    close_peer();
}

// ---- Full-screen loop: pacing, LOST, the escape hatch ----

typedef struct {
    int updates, draws, expose, lost_w, lost_h;
    int stop_after;
    bool answer;                // answer each swap with "frame shown", one update later
    size_t swaps_seen;
} fscounts;

// Each update stands for one step of time passing: the fake clock moves on
// (so the loop never waits for real) and the card answers the swaps it saw.
static void fs_update(void *u)
{
    fscounts *c = u;
    c->updates++;
    fake_advance(16667);
    card_drain();
    int swaps = count_byte(0x2C);
    if (c->answer) {
        for (; (int)c->swaps_seen < swaps; c->swaps_seen++)
            card_frame_shown();
    }
    if (c->updates >= c->stop_after)
        game_quit();
}

static void fs_draw(void *u)
{
    ((fscounts *)u)->draws++;
}

static void fs_event(const game_event *ev, void *u)
{
    fscounts *c = u;
    if (ev->type == GAME_EV_EXPOSE) {
        c->expose++;
        c->lost_w = ev->w;
        c->lost_h = ev->h;
    }
}

static void test_card_loop(void)
{
    game_callbacks cb = { .update = fs_update, .draw = fs_draw, .event = fs_event };

    // The card answers: a frame at least every second step (the answer comes
    // one update after the swap, the next frame one after that).
    CHECK(open_ready() == 0);
    fscounts c = { .stop_after = 60, .answer = true };
    CHECK(game_run(&cb, &c) == 0);
    card_drain();
    CHECK(c.updates == 60);
    CHECK(c.draws >= 28 && c.draws <= 31);
    CHECK(count_byte(0x2C) == c.draws);                 // each frame ends with one swap
    game_close();
    close_peer();

    // The card never answers: updates keep running while a frame is in
    // flight; a frame goes after the 100 ms give-up.
    CHECK(open_ready() == 0);
    c = (fscounts){ .stop_after = 60 };
    CHECK(game_run(&cb, &c) == 0);
    card_drain();
    CHECK(c.updates == 60);
    CHECK(c.draws >= 8 && c.draws <= 11);               // 1 s of steps, a frame per ~7 steps
    game_close();
    close_peer();

    // The card went back to terminal mode (an info that isn't 320x240
    // double): the mode again, the images re-uploaded, the whole screen exposed.
    CHECK(open_ready() == 0);
    uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 0, 0 };
    CHECK(game_image_upload(fvb, sizeof fvb) == 1);
    card_drain();
    size_t before = wire_n;
    card_info(6, FC_MODE_TERMINAL, 0);
    c = (fscounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0);
    card_drain();
    uint8_t mode[16], up[256];
    size_t mode_n = (size_t)fc_mode_switch(mode, sizeof mode, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
    size_t up_n = (size_t)fc_upload_image(up, sizeof up, 0, fvb, sizeof fvb);
    CHECK(memmem(wire + before, wire_n - before, mode, mode_n) != NULL);
    CHECK(memmem(wire + before, wire_n - before, up, up_n) != NULL);
    CHECK(c.expose == 1 && c.lost_w == GAME_W && c.lost_h == GAME_H);
    game_close();
    close_peer();

    // Events: keys and the mouse arrive as the card's, in game coordinates.
    CHECK(open_ready() == 0);
    uint8_t key[] = { FC_EV_KEYBOARD, 0x10, 0, 0, GAME_KEY_SPACE, ' ' };
    card_send(key, sizeof key);
    c = (fscounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && game_key_down(GAME_KEY_SPACE));
    game_close();
    close_peer();
}

static void test_escape(void)
{
    wm_event bs = { .type = WM_EV_CARD,
                    .card = { .type = FC_EV_KEYBOARD, .pressed = true,
                              .modifiers = GAME_MOD_CTRL | GAME_MOD_ALT, .key = { .hid = 0x2A } } };
    CHECK(gin_is_escape(&bs));
    bs.card.modifiers = GAME_MOD_CTRL;
    CHECK(!gin_is_escape(&bs));
    bs.card.modifiers = GAME_MOD_CTRL | GAME_MOD_ALT | GAME_MOD_SHIFT;
    CHECK(gin_is_escape(&bs));
    bs.card.pressed = false;
    CHECK(!gin_is_escape(&bs));
    bs.card.pressed = true;
    bs.card.key.hid = GAME_KEY_ESCAPE;
    CHECK(!gin_is_escape(&bs));
    bs.type = WM_EV_FOCUS;
    CHECK(!gin_is_escape(&bs));
}

// ---- Window <-> full screen at run time (9.17e2) ----

typedef struct {
    int updates, stop_after;
    int expose, key_up, key_down, enter_down;
    bool go_full, go_window;    // game_fullscreen on the first update
    int result, err;
} swcounts;

static void sw_update(void *u)
{
    swcounts *c = u;
    c->updates++;
    fake_advance(16667);
    if (c->updates == 1 && (c->go_full || c->go_window)) {
        errno = 0;
        c->result = game_fullscreen(c->go_full);
        c->err = errno;
    }
    if (c->updates >= c->stop_after)
        game_quit();
}

static void sw_event(const game_event *ev, void *u)
{
    swcounts *c = u;
    c->expose += ev->type == GAME_EV_EXPOSE;
    c->key_up += ev->type == GAME_EV_KEY_UP;
    c->key_down += ev->type == GAME_EV_KEY_DOWN;
    c->enter_down += ev->type == GAME_EV_KEY_DOWN && ev->key == 0x28;
}

static void script_card(void)       // the card's answers to a full-screen open
{
    card_peer = -1;
    canned_n = 0;
    wire_n = 0;
    card_info(6, FC_MODE_TERMINAL, 0);
    card_info(6, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
}

static void test_switch(void)
{
    game_callbacks cb = { .update = sw_update, .draw = fs_draw, .event = sw_event };
    uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 0, 0 };

    // Window -> full screen: images follow, a held key is released, one EXPOSE.
    open_game();
    int a = game_image_upload(fvb, sizeof fvb);
    int b = game_image_upload(fvb, sizeof fvb);
    CHECK(a == 1 && b == 2 && fake_slots_live() == 2);
    fake_push(&(wm_event){ .type = WM_EV_CARD,
                           .card = { .type = FC_EV_KEYBOARD, .pressed = true,
                                     .key = { .hid = GAME_KEY_SPACE } } });
    swcounts c = { .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && game_key_down(GAME_KEY_SPACE));
    script_card();
    CHECK(game_fullscreen(true) == 0);
    CHECK(game_is_fullscreen() && fake_lent());
    CHECK(game_fullscreen(true) == 0);                  // already: nothing more
    card_drain();
    uint8_t up[256];
    int n0 = fc_upload_image(up, sizeof up, 0, fvb, sizeof fvb);
    int n1 = fc_upload_image(up + n0, sizeof up - (size_t)n0, 1, fvb, sizeof fvb);
    CHECK(wire_has(up, (size_t)(n0 + n1)));             // each image, once
    CHECK(fake_slots_live() == 2);                      // the WM keeps its slots
    int w = 0, h = 0;
    CHECK(game_image_size(a, &w, &h) == 0 && w == 16 && h == 16);
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0);
    CHECK(c.key_up == 1 && c.expose == 1 && !game_key_down(GAME_KEY_SPACE));
    int c3 = game_image_upload(fvb, sizeof fvb);        // loaded in full screen
    CHECK(c3 == 3 && fake_slots_live() == 2);

    // Full screen -> window: the WM slots come back, the LOST re-uploads.
    CHECK(game_fullscreen(false) == 0);
    CHECK(!game_is_fullscreen() && !fake_lent());
    CHECK(fake_slots_live() == 3);                      // c3 got its WM slot
    CHECK(fake_uploads(0) == 1 && fake_uploads(2) == 0);
    fake_push(&(wm_event){ .type = WM_EV_LOST });
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && c.expose == 1);
    CHECK(fake_uploads(0) == 2 && fake_uploads(1) == 2 && fake_uploads(2) == 1);
    CHECK(game_fullscreen(false) == 0);                 // already a window
    close_peer();

    // A switch from a callback; a frame being built is dropped.
    script_card();
    c = (swcounts){ .stop_after = 3, .go_full = true };
    CHECK(game_run(&cb, &c) == 0 && c.result == 0 && game_is_fullscreen() && c.expose == 1);
    c = (swcounts){ .stop_after = 3, .go_window = true };
    CHECK(game_run(&cb, &c) == 0 && c.result == 0 && !game_is_fullscreen());
    game_close();
    close_peer();
    CHECK(!fake_lent());

    // The card refuses 320x240 double: the window stays, -1/ENOMEM.
    open_game();
    CHECK(game_image_upload(fvb, sizeof fvb) == 1);
    card_peer = -1;
    canned_n = 0;
    card_info(6, FC_MODE_TERMINAL, 0);
    card_info(6, FC_MODE_SINGLE, FC_RESOLUTION_640X480);
    errno = 0;
    CHECK(game_fullscreen(true) == -1 && errno == ENOMEM);
    CHECK(!game_is_fullscreen() && !fake_lent() && fake_slots_live() == 1);
    close_peer();
    // The WM won't lend (the window has no focus): -1/EPERM.
    fake_fail_lend(EPERM);
    errno = 0;
    CHECK(game_fullscreen(true) == -1 && errno == EPERM && !game_is_fullscreen());
    fake_fail_lend(0);
    game_close();
    errno = 0;
    CHECK(game_fullscreen(true) == -1 && errno == EINVAL);   // not open

    // No WM (the card opened alone): nothing to go back to.
    fake_reset();
    fake_fail_open(ENOENT);
    script_card();
    CHECK(game_open("t", GAME_FULLSCREEN) == 0);
    errno = 0;
    CHECK(game_fullscreen(false) == -1 && errno == ENOENT && game_is_fullscreen());
    CHECK(game_fullscreen(true) == 0);
    game_close();
    close_peer();
    fake_fail_open(0);

    // The WM is gone while full screen: leaving fails, we stay full screen.
    open_game();
    script_card();
    CHECK(game_fullscreen(true) == 0);
    card_drain();
    int old_peer = card_peer;           // open until the game has closed its end
    card_peer = -1;
    canned_n = 0;
    wire_n = 0;
    card_info(6, FC_MODE_TERMINAL, 0);
    card_info(6, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
    fake_fail_lend(EPIPE);
    errno = 0;
    CHECK(game_fullscreen(false) == -1 && errno == ENOENT && game_is_fullscreen());
    close(old_peer);
    fake_fail_lend(0);
    game_close();
    close_peer();
}

static void test_toggle_key(void)
{
    game_callbacks cb = { .update = sw_update, .draw = fs_draw, .event = sw_event };

    // Ctrl+Enter in the window: switches, the game sees neither key event.
    open_game();
    script_card();
    fake_push(&(wm_event){ .type = WM_EV_CARD,
                           .card = { .type = FC_EV_KEYBOARD, .pressed = true, .modifiers = GAME_MOD_CTRL,
                                     .key = { .hid = 0x28 } } });
    swcounts c = { .stop_after = 3 };
    CHECK(game_run(&cb, &c) == 0);
    CHECK(game_is_fullscreen() && c.key_down == 0 && c.expose == 1);
    // Its release comes from the card: swallowed. Ctrl+Enter again: back.
    uint8_t enter_up[] = { FC_EV_KEYBOARD, 0x00, 0, 0, 0x28, '\n' };
    uint8_t ctrl_enter[] = { FC_EV_KEYBOARD, 0x10 | GAME_MOD_CTRL, 0, 0, 0x28, '\n' };
    card_send(enter_up, sizeof enter_up);
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && c.key_up == 0 && game_is_fullscreen());
    card_send(ctrl_enter, sizeof ctrl_enter);
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && !game_is_fullscreen() && !fake_lent() && c.key_down == 0);

    // Toggle off: Ctrl+Enter is an ordinary key; with other modifiers too.
    game_set_toggle(false);
    fake_push(&(wm_event){ .type = WM_EV_CARD,
                           .card = { .type = FC_EV_KEYBOARD, .pressed = true, .modifiers = GAME_MOD_CTRL,
                                     .key = { .hid = 0x28 } } });
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && !game_is_fullscreen() && c.enter_down == 1);
    game_set_toggle(true);
    fake_push(&(wm_event){ .type = WM_EV_CARD,
                           .card = { .type = FC_EV_KEYBOARD, .pressed = true,
                                     .modifiers = GAME_MOD_CTRL | GAME_MOD_SHIFT, .key = { .hid = 0x28 } } });
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && !game_is_fullscreen() && c.enter_down == 1);
    game_close();
    close_peer();

    // A failed switch (no WM to go back to) is logged and the game goes on.
    fake_reset();
    fake_fail_open(ENOENT);
    script_card();
    CHECK(game_open("t", GAME_FULLSCREEN) == 0);
    card_send(ctrl_enter, sizeof ctrl_enter);
    c = (swcounts){ .stop_after = 2 };
    CHECK(game_run(&cb, &c) == 0 && game_is_fullscreen() && c.key_down == 0);
    game_close();
    close_peer();
    fake_fail_open(0);
}

int main(void)
{
    test_clock();
    test_set_fps();
    test_input();
    test_draw();
    test_images();
    test_loop();
    test_pace();
    test_card_open();
    test_card_pointer();
    test_card_slots();
    test_card_loop();
    test_escape();
    test_switch();
    test_toggle_key();
    if (failures) {
        printf("test_game: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_game: all %d checks passed\n", checks);
    return 0;
}
