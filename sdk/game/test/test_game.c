// Host unit tests for the game library (sdk/game, task 9.17a), against the
// fake backend (fake_backend.h). Run with `make test` in kernel/.
#include <errno.h>
#include <stdio.h>
#include <string.h>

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

    errno = 0;
    CHECK(game_scroll(0, 8, 0) == -1 && errno == ENOTSUP);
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

int main(void)
{
    test_clock();
    test_set_fps();
    test_input();
    test_draw();
    test_images();
    test_loop();
    if (failures) {
        printf("test_game: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_game: all %d checks passed\n", checks);
    return 0;
}
