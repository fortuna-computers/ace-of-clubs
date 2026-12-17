// The ring of whole events (gfx_events.h). Each event is stored as a
// length byte followed by its bytes; both may wrap around the end.
#include "gfx_events.h"

#include <stdbool.h>

static uint8_t at(const gfx_events_t *r, size_t offset)
{
    return r->data[(r->head + offset) % GFX_EVENTS_SIZE];
}

// Bytes the oldest event takes in the ring, its length byte included.
static size_t oldest_size(const gfx_events_t *r)
{
    return 1 + (size_t)at(r, 0);
}

static void drop_oldest(gfx_events_t *r)
{
    size_t size = oldest_size(r);
    r->head = (r->head + size) % GFX_EVENTS_SIZE;
    r->used -= size;
    r->count--;
}

// Remove the oldest event that is not an Expose, moving the newer bytes
// back over it (the order is kept). False when every event is an Expose.
static bool drop_oldest_non_expose(gfx_events_t *r)
{
    size_t off = 0;
    for (size_t i = 0; i < r->count; i++) {
        size_t size = 1 + (size_t)at(r, off);
        if (at(r, off + 1) != GFX_EVENT_EXPOSE) {
            for (size_t k = off; k + size < r->used; k++)
                r->data[(r->head + k) % GFX_EVENTS_SIZE] = at(r, k + size);
            r->used -= size;
            r->count--;
            return true;
        }
        off += size;
    }
    return false;
}

void gfx_events_init(gfx_events_t *r)
{
    gfx_events_clear(r);
    r->dropped = 0;
    r->dropped_exposes = 0;
}

int gfx_events_put(gfx_events_t *r, const uint8_t *event, size_t n)
{
    if (n == 0 || n > GFX_EVENT_MAX)
        return -1;
    int dropped = 0;
    while (GFX_EVENTS_SIZE - r->used < 1 + n) {
        if (drop_oldest_non_expose(r)) {
            dropped++;
        } else if (event[0] != GFX_EVENT_EXPOSE) {
            // Only Exposes wait: they outrank this event.
            r->dropped += (uint32_t)dropped + 1;
            return dropped + 1;
        } else {
            drop_oldest(r);
            dropped++;
            r->dropped_exposes++;
        }
    }
    size_t tail = (r->head + r->used) % GFX_EVENTS_SIZE;
    r->data[tail] = (uint8_t)n;
    for (size_t i = 0; i < n; i++)
        r->data[(tail + 1 + i) % GFX_EVENTS_SIZE] = event[i];
    r->used += 1 + n;
    r->count++;
    r->dropped += (uint32_t)dropped;
    return dropped;
}

int gfx_events_take(gfx_events_t *r, uint8_t *buf, size_t len)
{
    if (len == 0)
        return 0;
    if (r->count > 0 && at(r, 0) > len)
        return -1;
    size_t taken = 0;
    while (r->count > 0 && taken + at(r, 0) <= len) {
        size_t n = at(r, 0);
        for (size_t i = 0; i < n; i++)
            buf[taken + i] = at(r, 1 + i);
        taken += n;
        drop_oldest(r);
    }
    return (int)taken;
}

void gfx_events_clear(gfx_events_t *r)
{
    r->head = 0;
    r->used = 0;
    r->count = 0;
}
