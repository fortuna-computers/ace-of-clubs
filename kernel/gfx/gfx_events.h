// The graphics card's events waiting for the events fd: a ring of whole
// events, each kept as the raw bytes the card sent (what fc_parser_feed
// takes). Plain C with no waiting and no locks, so it runs in host tests;
// gfx.c adds the lock. Private to the gfx module.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Bytes the ring holds, one length byte per event included.
#define GFX_EVENTS_SIZE 4096

// The largest event this ring takes (an event's length is kept in a byte).
#define GFX_EVENT_MAX 255

typedef struct {
    uint8_t data[GFX_EVENTS_SIZE];
    size_t head;          // where the oldest event's length byte is
    size_t used;          // bytes in use (length bytes included)
    size_t count;         // events waiting
    uint32_t dropped;     // events dropped to make room, ever
} gfx_events_t;

// An empty ring; dropped back to 0.
void gfx_events_init(gfx_events_t *r);

// Store one whole event of n bytes (1..GFX_EVENT_MAX), dropping the oldest
// whole events until it fits (each counted in dropped). Returns how many it
// dropped, or -1 for a bad n (nothing changes).
int gfx_events_put(gfx_events_t *r, const uint8_t *event, size_t n);

// Take as many whole events as fit in len bytes, oldest first, packed one
// after another (no length bytes). Returns the bytes taken; 0 when the ring
// is empty (or len is 0); -1 when the next event alone is larger than len
// (nothing is taken).
int gfx_events_take(gfx_events_t *r, uint8_t *buf, size_t len);

// Drop every waiting event (not counted in dropped).
void gfx_events_clear(gfx_events_t *r);
