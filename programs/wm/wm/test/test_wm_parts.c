// Host unit tests for the window manager's plain-C parts: ids and slots,
// batch assembly, motion merging, the pointer grab and the escape keys.
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "wm_alloc.h"
#include "wm_batch.h"
#include "wm_route.h"

// ---- Ids and slots ----------------------------------------------------

static bool used_ids[65536];

static bool id_used(void *ctx, uint16_t id)
{
    (void)ctx;
    return used_ids[id];
}

static void test_ids(void)
{
    wm_ids ids = { 0 };
    assert(wm_ids_next(&ids, id_used, NULL) == 1);
    assert(wm_ids_next(&ids, id_used, NULL) == 2);   // 1 is free again, but not reused at once
    used_ids[3] = used_ids[4] = true;
    assert(wm_ids_next(&ids, id_used, NULL) == 5);   // skips ids in use
    ids.last = WM_ID_MAX - 1;
    assert(wm_ids_next(&ids, id_used, NULL) == WM_ID_MAX);
    assert(wm_ids_next(&ids, id_used, NULL) == 1);   // wraps, never 0 nor above WM_ID_MAX
    for (int i = 1; i <= WM_ID_MAX; i++)
        used_ids[i] = true;
    assert(wm_ids_next(&ids, id_used, NULL) == 0);
    memset(used_ids, 0, sizeof used_ids);
}

static void test_slots(void)
{
    uint8_t owners[8] = { 0 };
    wm_slots fonts = { .owner = owners, .first = 8, .count = 8 };
    for (int i = 0; i < 8; i++)
        assert(wm_slot_alloc(&fonts, 1) == 8 + i);   // lowest free
    assert(wm_slot_alloc(&fonts, 2) == -ENOSPC);
    assert(wm_slot_count(&fonts, 1) == 8);
    assert(wm_slot_free(&fonts, 10, 2) == -EPERM);
    assert(wm_slot_free(&fonts, 7, 1) == -EINVAL);   // outside the range
    assert(wm_slot_free(&fonts, 10, 1) == 0);
    assert(wm_slot_free(&fonts, 10, 1) == -EINVAL);  // already free
    assert(wm_slot_owner(&fonts, 10) == 0 && wm_slot_owner(&fonts, 16) == -1);
    assert(wm_slot_alloc(&fonts, 2) == 10);          // a freed slot comes back
    assert(wm_slot_owner(&fonts, 10) == 2);
}

// The back buffer's memory rule (task 9.17f1): 320x240 needs two blocks of
// 160 x 240 = 38400 bytes.
static void test_double_fits(void)
{
    assert(wm_double_fits(76800, 38400, 320, 240));          // exactly enough
    assert(!wm_double_fits(76799, 38400, 320, 240));         // one byte short in total
    assert(!wm_double_fits(76800, 38399, 320, 240));         // one byte short in the block
    assert(wm_double_fits(2 * 120 * 10, 120 * 10, 239, 10)); // an odd width rounds up
    assert(!wm_double_fits(2 * 119 * 10, 119 * 10, 239, 10));
    assert(wm_double_fits(0, 0, 0, 0));
}

// ---- Batches ----------------------------------------------------------

static uint8_t payload[3 * WM_DRAW_CONT_DATA];

static wm_msg draw(uint8_t flags, uint16_t window, uint32_t total, size_t off, size_t len)
{
    return (wm_msg){ .type = WM_DRAW, .id = window,
                     .chunk = { .flags = flags, .total = total, .data = payload + off, .len = len } };
}

static void test_batch_one_message(void)
{
    wm_batch b = { 0 };
    bool discarded;
    wm_msg m = draw(0, 3, 10, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_DONE && !discarded);
    assert(b.total == 10 && b.id == 3 && memcmp(b.buf + WM_BATCH_HEADROOM, payload, 10) == 0);
    wm_batch_clear(&b);
    assert(b.type == 0 && b.buf == NULL);
}

static void test_batch_continuations(void)
{
    wm_batch b = { 0 };
    bool discarded;
    size_t total = 2 * WM_DRAW_CONT_DATA + 100;
    size_t first = WM_DRAW_FIRST_DATA;
    wm_msg m = draw(WM_CHUNK_MORE, 3, (uint32_t)total, 0, first);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    m = draw(WM_CHUNK_MORE | WM_CHUNK_CONT, 3, 0, first, WM_DRAW_CONT_DATA);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    m = draw(WM_CHUNK_CONT, 3, 0, first + WM_DRAW_CONT_DATA, total - first - WM_DRAW_CONT_DATA);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_DONE);
    assert(memcmp(b.buf + WM_BATCH_HEADROOM, payload, total) == 0);
    wm_batch_clear(&b);
}

static void test_batch_refusals(void)
{
    wm_batch b = { 0 };
    bool discarded;
    // Over the cap: refused, and its continuations are dropped.
    wm_msg m = draw(WM_CHUNK_MORE, 3, WM_BATCH_MAX + 1, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == -EMSGSIZE);
    m = draw(WM_CHUNK_MORE | WM_CHUNK_CONT, 3, 0, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_SKIPPED);
    m = draw(WM_CHUNK_CONT, 3, 0, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_SKIPPED);
    assert(wm_batch_feed(&b, &m, &discarded) == -EPROTO);   // skipping ended: a stray

    // A new first message mid-batch: the old batch is discarded whole.
    m = draw(WM_CHUNK_MORE, 3, 20, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    m = draw(0, 4, 5, 0, 5);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_DONE && discarded);
    assert(b.id == 4 && b.total == 5);
    wm_batch_clear(&b);

    // Another message type mid-batch: the caller discards.
    m = draw(WM_CHUNK_MORE, 3, 20, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    assert(wm_batch_discard(&b) && !wm_batch_discard(&b));
    m = draw(WM_CHUNK_CONT, 3, 0, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == -EPROTO);

    // Lengths that don't add up.
    m = draw(WM_CHUNK_MORE, 3, 10, 0, 10);   // "more", but all is there
    assert(wm_batch_feed(&b, &m, &discarded) == -EINVAL && b.type == 0);
    m = draw(0, 3, 20, 0, 10);               // the last, but short
    assert(wm_batch_feed(&b, &m, &discarded) == -EINVAL && b.type == 0);
    m = draw(WM_CHUNK_MORE, 3, 20, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    m = draw(WM_CHUNK_CONT, 3, 0, 0, 11);    // past the total
    assert(wm_batch_feed(&b, &m, &discarded) == -EINVAL && b.type == 0);
    m = draw(WM_CHUNK_MORE, 3, 20, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_MORE);
    m = draw(WM_CHUNK_CONT, 4, 0, 0, 10);    // another window's continuation
    assert(wm_batch_feed(&b, &m, &discarded) == -EPROTO && b.type == 0);
    m = draw(0, 3, 0, 0, 0);
    assert(wm_batch_feed(&b, &m, &discarded) == -EINVAL);

    // The caller refuses a first message (not its window).
    m = draw(WM_CHUNK_MORE, 9, 20, 0, 10);
    wm_batch_refuse(&b, &m);
    m = draw(WM_CHUNK_CONT, 9, 0, 0, 10);
    assert(wm_batch_feed(&b, &m, &discarded) == WM_BATCH_SKIPPED);
}

// ---- Motion merging ---------------------------------------------------

static FcEvent motion(uint16_t window, int16_t x, int16_t dx, int16_t dy)
{
    return (FcEvent){ .type = FC_EV_MOUSE_MOTION, .window = window,
                      .mouse_motion = { .x = x, .y = 0, .dx = dx, .dy = dy } };
}

static void test_motion_merging(void)
{
    wm_motion_hold h = { 0 };
    FcEvent ev = motion(1, 10, 1, 1), out;
    for (int fill = 0; fill < WM_MERGE_AT; fill++)
        assert(wm_motion_offer(&h, &ev, fill));   // under the threshold: sent
    assert(!wm_motion_take(&h, &out));

    ev = motion(1, 10, 2, -1);
    assert(!wm_motion_offer(&h, &ev, WM_MERGE_AT));   // held
    ev = motion(1, 20, 3, -2);
    assert(!wm_motion_offer(&h, &ev, WM_MERGE_AT));   // replaces, sums
    ev = motion(2, 30, 1, 1);
    assert(!wm_motion_offer(&h, &ev, 0));             // held one waiting: merged, never overtaken
    assert(h.merged == 2);
    assert(wm_motion_take(&h, &out));
    assert(out.window == 2 && out.mouse_motion.x == 30);   // the newest window and position
    assert(out.mouse_motion.dx == 6 && out.mouse_motion.dy == -2);   // all the distance
    assert(!wm_motion_take(&h, &out));
    assert(wm_motion_offer(&h, &ev, 0));              // room again: sent
}

// ---- Pointer grab -----------------------------------------------------

// Window 1: client at (100, 50), frame at (99, 33). Window 2: client at
// (300, 200), frame at (299, 183). The root: (0, 0).
static bool origin(void *ctx, uint16_t window, FcPart part, int *x, int *y)
{
    (void)ctx;
    bool frame = part == FC_PART_FRAME;
    switch (window) {
    case 0: *x = 0; *y = 0; return true;
    case 1: *x = frame ? 99 : 100; *y = frame ? 33 : 50; return true;
    case 2: *x = frame ? 299 : 300; *y = frame ? 183 : 200; return true;
    default: return false;
    }
}

static FcEvent button(uint16_t window, FcPart part, uint8_t b, bool pressed, int16_t x, int16_t y)
{
    return (FcEvent){ .type = FC_EV_MOUSE_BUTTON, .window = window, .part = part,
                      .pressed = pressed, .mouse_button = { .button = b, .x = x, .y = y } };
}

static void test_grab(void)
{
    wm_grab g = { 0 };
    FcEvent out;
    FcEvent ev = button(1, FC_PART_CLIENT, FC_BUTTON_LEFT, true, 5, 5);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == (WM_ROUTE_DELIVER | WM_ROUTE_STARTED));
    assert(g.active && g.window == 1 && out.window == 1);

    // Over window 2's client part: window 1's coordinates.
    ev = motion(2, 10, 0, 0);
    ev.part = FC_PART_CLIENT;
    ev.mouse_motion.y = 20;
    ev.mouse_motion.buttons = 1;
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER);
    assert(out.window == 1 && out.part == FC_PART_CLIENT);
    assert(out.mouse_motion.x == 300 + 10 - 100 && out.mouse_motion.y == 200 + 20 - 50);
    // Over window 2's frame and over the root.
    ev.part = FC_PART_FRAME;
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER);
    assert(out.mouse_motion.x == 299 + 10 - 100 && out.mouse_motion.y == 183 + 20 - 50);
    ev.window = 0;
    ev.part = FC_PART_CLIENT;
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER);
    assert(out.mouse_motion.x == -90 && out.mouse_motion.y == -30);

    // A second button, then both released: the grab ends with the last one.
    ev = button(0, FC_PART_CLIENT, FC_BUTTON_RIGHT, true, 0, 0);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER && out.window == 1);
    ev = button(0, FC_PART_CLIENT, FC_BUTTON_LEFT, false, 0, 0);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER && g.active);
    ev = button(2, FC_PART_CLIENT, FC_BUTTON_RIGHT, false, 1, 2);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == (WM_ROUTE_DELIVER | WM_ROUTE_ENDED));
    assert(!g.active && out.window == 1 && out.mouse_button.x == 201 && out.mouse_button.y == 152);

    // Without a grab: as the card sent it; the root's and frames' are the WM's.
    ev = motion(2, 10, 0, 0);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER && out.window == 2);
    ev.window = 0;
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == 0);

    // A frame press starts none; neither does the wheel.
    ev = button(1, FC_PART_FRAME, FC_BUTTON_LEFT, true, 5, 5);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == 0 && !g.active);
    ev = button(1, FC_PART_CLIENT, FC_BUTTON_WHEEL_UP, true, 5, 5);
    assert(wm_grab_route(&g, &ev, origin, NULL, &out) == WM_ROUTE_DELIVER && !g.active);

    // The grab's window destroyed: the grab ends.
    ev = button(1, FC_PART_CLIENT, FC_BUTTON_LEFT, true, 5, 5);
    wm_grab_route(&g, &ev, origin, NULL, &out);
    assert(!wm_grab_window_gone(&g, 2) && wm_grab_window_gone(&g, 1) && !g.active);
}

// ---- Escape keys ------------------------------------------------------

static FcEvent key(uint8_t hid, bool pressed, uint8_t mods)
{
    return (FcEvent){ .type = FC_EV_KEYBOARD, .pressed = pressed, .modifiers = mods,
                      .key = { .hid = hid } };
}

static void test_escape_keys(void)
{
    wm_keys k = { 0 };
    FcEvent ev = key(WM_HID_BACKSPACE, true, 0x06);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_QUIT);
    ev = key(WM_HID_BACKSPACE, false, 0);   // Ctrl+Alt already let go
    assert(wm_keys_filter(&k, &ev) == WM_KEY_SWALLOW);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_FORWARD);   // only the one release

    ev = key(WM_HID_W, true, 0x06 | 0x01);   // Shift too
    assert(wm_keys_filter(&k, &ev) == WM_KEY_DISCONNECT);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_DISCONNECT);   // repeat
    ev = key(WM_HID_W, false, 0x06);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_SWALLOW);
    assert(k.n == 0);

    // The same keys without Ctrl+Alt are the application's.
    ev = key(WM_HID_W, true, 0x02);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_FORWARD);
    ev = key(WM_HID_BACKSPACE, true, 0x04);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_FORWARD);
    ev = key(WM_HID_BACKSPACE, false, 0x04);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_FORWARD);

    // A press the WM kept for itself (F10, a shortcut): its release too, once.
    wm_keys_keep(&k, 0x43);
    wm_keys_keep(&k, 0x43);   // a repeat
    assert(k.n == 1);
    ev = key(0x43, false, 0);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_SWALLOW);
    assert(wm_keys_filter(&k, &ev) == WM_KEY_FORWARD);
}

// ---- Key repeat ---------------------------------------------------------------

static FcEvent key_ev(uint8_t hid, bool pressed)
{
    FcEvent ev = { .type = FC_EV_KEYBOARD, .pressed = pressed, .key.hid = hid };
    return ev;
}

static void test_repeat(void)
{
    wm_repeat r = { 0 };
    FcEvent a = key_ev(0x04, true), a_up = key_ev(0x04, false), out;
    assert(wm_repeat_timeout(&r, 0) == -1);
    wm_repeat_event(&r, &a, 1000);
    assert(wm_repeat_timeout(&r, 1000) == WM_REPEAT_DELAY_MS);
    assert(!wm_repeat_due(&r, 1000 + WM_REPEAT_DELAY_MS - 1, &out));
    assert(wm_repeat_due(&r, 1000 + WM_REPEAT_DELAY_MS, &out) && out.key.hid == 0x04);
    assert(!wm_repeat_due(&r, 1000 + WM_REPEAT_DELAY_MS, &out));
    assert(wm_repeat_timeout(&r, 1000 + WM_REPEAT_DELAY_MS) == WM_REPEAT_PERIOD_MS);
    wm_repeat_event(&r, &a, 1700);   // our own repeat does not restart the delay
    assert(wm_repeat_due(&r, 1000 + WM_REPEAT_DELAY_MS + WM_REPEAT_PERIOD_MS, &out));
    assert(wm_repeat_timeout(&r, 9999) == 0);   // late: due now, once
    assert(wm_repeat_due(&r, 9999, &out) && !wm_repeat_due(&r, 9999, &out));

    wm_repeat_event(&r, &a_up, 2000);   // release stops
    assert(wm_repeat_timeout(&r, 2000) == -1);

    FcEvent b = key_ev(0x05, true), b_up = key_ev(0x05, false);
    wm_repeat_event(&r, &a, 0);
    wm_repeat_event(&r, &b, 100);   // another key: it repeats instead
    assert(wm_repeat_due(&r, 600, &out) && out.key.hid == 0x05);
    wm_repeat_event(&r, &a_up, 610);   // release of a stale key: no effect
    assert(r.active);
    FcEvent shift = key_ev(0xE1, true), shift_up = key_ev(0xE1, false);
    wm_repeat_event(&r, &shift, 620);   // a modifier going down stops it
    assert(!r.active);
    wm_repeat_event(&r, &shift_up, 630);
    assert(!r.active);
    wm_repeat_event(&r, &b, 700);
    wm_repeat_event(&r, &shift_up, 710);   // and going up
    assert(!r.active);
    FcEvent caps = key_ev(0x39, true);
    wm_repeat_event(&r, &caps, 800);   // lock keys never repeat
    assert(!r.active);
    wm_repeat_event(&r, &b, 900);
    wm_repeat_stop(&r);
    assert(!r.active);
    (void)b_up;
}

int main(void)
{
    test_repeat();
    test_ids();
    test_slots();
    test_double_fits();
    test_batch_one_message();
    test_batch_continuations();
    test_batch_refusals();
    test_motion_merging();
    test_grab();
    test_escape_keys();
    printf("test_wm_parts: all passed\n");
    return 0;
}
