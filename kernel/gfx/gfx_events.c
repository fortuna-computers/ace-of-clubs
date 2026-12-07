// The ring of whole events (gfx_events.h). Each event is stored as a
// length byte followed by its bytes; both may wrap around the end.
#include "gfx_events.h"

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

void gfx_events_init(gfx_events_t *r)
{
    gfx_events_clear(r);
    r->dropped = 0;
}

int gfx_events_put(gfx_events_t *r, const uint8_t *event, size_t n)
{
    if (n == 0 || n > GFX_EVENT_MAX)
        return -1;
    int dropped = 0;
    while (GFX_EVENTS_SIZE - r->used < 1 + n) {
        drop_oldest(r);
        dropped++;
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
