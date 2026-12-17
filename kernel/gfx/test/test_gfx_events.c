// Host unit tests for the graphics card's event ring (gfx_events.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "gfx_events.h"

static gfx_events_t ring;

// An event of n bytes, each byte = tag (so a mix-up shows).
static void put(uint8_t tag, size_t n, int dropped_expected)
{
    uint8_t ev[GFX_EVENT_MAX];
    memset(ev, tag, n);
    assert(gfx_events_put(&ring, ev, n) == dropped_expected);
}

static void test_in_and_out_whole(void)
{
    gfx_events_init(&ring);
    uint8_t buf[64];
    assert(gfx_events_take(&ring, buf, sizeof buf) == 0);   // empty
    put(1, 3, 0);    // an echo
    put(2, 22, 0);   // an info
    put(3, 6, 0);    // a key
    assert(ring.count == 3);
    assert(gfx_events_take(&ring, buf, 0) == 0);
    // 30 bytes: the first two fit (25), the third (6) doesn't.
    assert(gfx_events_take(&ring, buf, 30) == 25);
    for (int i = 0; i < 3; i++)
        assert(buf[i] == 1);
    for (int i = 3; i < 25; i++)
        assert(buf[i] == 2);
    assert(ring.count == 1);
    assert(gfx_events_take(&ring, buf, sizeof buf) == 6);
    assert(buf[0] == 3 && buf[5] == 3);
    assert(ring.count == 0 && ring.used == 0);
}

static void test_buffer_too_small(void)
{
    gfx_events_init(&ring);
    uint8_t buf[64];
    put(7, 22, 0);
    assert(gfx_events_take(&ring, buf, 21) == -1);
    assert(ring.count == 1);   // nothing taken
    assert(gfx_events_take(&ring, buf, 22) == 22);
}

static void test_bad_sizes(void)
{
    gfx_events_init(&ring);
    uint8_t ev[GFX_EVENT_MAX + 1] = { 0 };
    assert(gfx_events_put(&ring, ev, 0) == -1);
    assert(gfx_events_put(&ring, ev, GFX_EVENT_MAX + 1) == -1);
    assert(ring.count == 0);
}

static void test_wrap_around(void)
{
    gfx_events_init(&ring);
    uint8_t buf[32];
    // Events of 23 bytes in the ring (22 + length byte) go around it many
    // times: GFX_EVENTS_SIZE is not a multiple of 23, so they wrap mid-event.
    for (int i = 0; i < 1000; i++) {
        put((uint8_t)i, 22, 0);
        assert(gfx_events_take(&ring, buf, sizeof buf) == 22);
        for (int k = 0; k < 22; k++)
            assert(buf[k] == (uint8_t)i);
    }
    assert(ring.count == 0 && ring.dropped == 0);
}

static void test_full_drops_oldest(void)
{
    gfx_events_init(&ring);
    // 4 bytes each in the ring: exactly GFX_EVENTS_SIZE / 4 fit.
    int fit = GFX_EVENTS_SIZE / 4;
    for (int i = 0; i < fit; i++)
        put((uint8_t)(i % 200 + 10), 3, 0);   // never tag 5, an Expose
    assert((int)ring.count == fit && ring.used == GFX_EVENTS_SIZE);
    put(0xAA, 3, 1);            // one oldest echo goes
    put(0xBB, 22, 6);           // 23 bytes: six echoes go
    assert(ring.dropped == 7);
    assert((int)ring.count == fit - 7 + 2);
    uint8_t buf[3];
    assert(gfx_events_take(&ring, buf, sizeof buf) == 3);
    assert(buf[0] == 17);       // events 0..6 were dropped
    // The newest two are last, whole.
    uint8_t all[GFX_EVENTS_SIZE];
    int n = gfx_events_take(&ring, all, sizeof all);
    assert(n == (fit - 8) * 3 + 3 + 22);
    assert(all[n - 23] == 0xAA && all[n - 22] == 0xBB && all[n - 1] == 0xBB);
    gfx_events_clear(&ring);
    assert(ring.count == 0 && ring.dropped == 7);
    gfx_events_init(&ring);
    assert(ring.dropped == 0);
}

// Fill the ring with events of 3 bytes (4 in the ring), tags from pattern(i).
static int fill3(uint8_t (*tag)(int))
{
    gfx_events_init(&ring);
    int fit = GFX_EVENTS_SIZE / 4;
    for (int i = 0; i < fit; i++)
        put(tag(i), 3, 0);
    return fit;
}

static uint8_t every_third_non_expose(int i) { return i % 3 == 0 ? 1 : GFX_EVENT_EXPOSE; }
static uint8_t only_exposes(int i) { (void)i; return GFX_EVENT_EXPOSE; }

// Takes the 3-byte events left one by one, returning their tags in order.
static int drain(uint8_t *tags)
{
    uint8_t ev[3];
    int c = 0;
    while (gfx_events_take(&ring, ev, sizeof ev) == 3)
        tags[c++] = ev[0];
    return c;
}

static void test_expose_outlives_older_events(void)
{
    int fit = fill3(every_third_non_expose);
    // Event 0 is a non-Expose, 1 and 2 Exposes: the new Expose takes 0's place.
    put(GFX_EVENT_EXPOSE, 3, 1);
    assert(ring.dropped == 1 && ring.dropped_exposes == 0);
    uint8_t tags[GFX_EVENTS_SIZE / 4 + 1];
    assert(drain(tags) == fit);
    assert(tags[0] == GFX_EVENT_EXPOSE && tags[1] == GFX_EVENT_EXPOSE);   // events 1, 2
    assert(tags[2] == 1);                                                 // event 3
    assert(tags[fit - 1] == GFX_EVENT_EXPOSE);                           // the new one
}

static void test_several_dropped_for_a_big_event(void)
{
    fill3(every_third_non_expose);
    put(GFX_EVENT_EXPOSE, 22, 6);   // 23 bytes: six 4-byte events go (not all the oldest)
    assert(ring.dropped == 6 && ring.dropped_exposes == 0);
    // Every Expose that was there is still there: 2 of each 3 events,
    // the six dropped being the first six non-Exposes.
    uint8_t buf[GFX_EVENTS_SIZE];
    int n = gfx_events_take(&ring, buf, sizeof buf);
    int exposes = 0;
    for (int i = 0; i < n; i++)
        if (buf[i] == GFX_EVENT_EXPOSE) exposes++;
    int fit = GFX_EVENTS_SIZE / 4;
    int expose_events = fit - (fit + 2) / 3;
    assert(exposes == expose_events * 3 + 22);
    assert(buf[0] == GFX_EVENT_EXPOSE);   // event 1: first non-Expose gone, order kept
}

static void test_removal_across_the_wrap(void)
{
    gfx_events_init(&ring);
    uint8_t buf[64];
    // Move the head to 17 bytes before the end, then fill with 23-byte events
    // (not a divisor of the size) so one wraps and sits among the removed.
    for (int i = 0; i < (GFX_EVENTS_SIZE - 17) / 23; i++) {
        put(9, 22, 0);
        assert(gfx_events_take(&ring, buf, sizeof buf) == 22);
    }
    gfx_events_init(&ring);
    ring.head = GFX_EVENTS_SIZE - 17;
    int c = 0;
    while (GFX_EVENTS_SIZE - ring.used >= 23) {
        put((uint8_t)(c % 2 ? GFX_EVENT_EXPOSE : 40 + c), 22, 0);
        c++;
    }
    put(GFX_EVENT_EXPOSE, 22, 1);   // drops event 0 (a non-Expose), moving the rest
    assert((int)ring.count == c);
    for (int i = 1; i <= c; i++) {
        assert(gfx_events_take(&ring, buf, 22) == 22);
        uint8_t want = i == c ? GFX_EVENT_EXPOSE : (i % 2 ? GFX_EVENT_EXPOSE : (uint8_t)(40 + i));
        for (int k = 0; k < 22; k++)
            assert(buf[k] == want);
    }
}

static void test_all_exposes_new_other_is_dropped(void)
{
    int fit = fill3(only_exposes);
    put(2, 3, 1);                   // a key: dropped itself
    assert(ring.dropped == 1 && ring.dropped_exposes == 0);
    assert((int)ring.count == fit && ring.used == GFX_EVENTS_SIZE);
}

static void test_all_exposes_new_expose_drops_oldest(void)
{
    int fit = fill3(only_exposes);
    put(GFX_EVENT_EXPOSE, 3, 1);
    assert(ring.dropped == 1 && ring.dropped_exposes == 1);
    assert((int)ring.count == fit);
}

int main(void)
{
    test_in_and_out_whole();
    test_buffer_too_small();
    test_bad_sizes();
    test_wrap_around();
    test_full_drops_oldest();
    test_expose_outlives_older_events();
    test_several_dropped_for_a_big_event();
    test_removal_across_the_wrap();
    test_all_exposes_new_other_is_dropped();
    test_all_exposes_new_expose_drops_oldest();
    printf("test_gfx_events: all passed\n");
    return 0;
}
