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
        put((uint8_t)i, 3, 0);
    assert((int)ring.count == fit && ring.used == GFX_EVENTS_SIZE);
    put(0xAA, 3, 1);            // one oldest echo goes
    put(0xBB, 22, 6);           // 23 bytes: six echoes go
    assert(ring.dropped == 7);
    assert((int)ring.count == fit - 7 + 2);
    uint8_t buf[3];
    assert(gfx_events_take(&ring, buf, sizeof buf) == 3);
    assert(buf[0] == 7);        // events 0..6 were dropped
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

int main(void)
{
    test_in_and_out_whole();
    test_buffer_too_small();
    test_bad_sizes();
    test_wrap_around();
    test_full_drops_oldest();
    printf("test_gfx_events: all passed\n");
    return 0;
}
