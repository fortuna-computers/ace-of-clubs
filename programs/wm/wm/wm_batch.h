// A client's batch: the DRAW (or UPLOAD) messages of one drawing (or one
// file) put back together, so the card gets it in one write and never a
// part of it. Plain C, host-tested (test/test_wm_parts.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "wm_proto.h"

// Bytes kept free before the data, for the card command that goes in front
// of it in the same write (set target, the upload header).
#define WM_BATCH_HEADROOM 16

typedef struct {
    uint8_t type;      // WM_DRAW or WM_UPLOAD while one is being put together; 0: none
    uint16_t id;       // its window or slot
    uint16_t req;      // UPLOAD's request number
    uint32_t total, have;
    uint8_t *buf;      // WM_BATCH_HEADROOM + total bytes
    bool skipping;     // a refused batch: its continuations are dropped
} wm_batch;

enum {
    WM_BATCH_MORE = 0,      // taken; more messages to come
    WM_BATCH_DONE = 1,      // the batch is whole: data at buf + WM_BATCH_HEADROOM
    WM_BATCH_SKIPPED = 2,   // a refused batch's continuation, dropped
};

// Take a DRAW or UPLOAD message. A first message while another batch is
// being put together discards that one (*discarded set). Returns one of
// the above, or -EMSGSIZE (total over WM_BATCH_MAX), -EINVAL (lengths that
// don't add up), -EPROTO (a continuation of no batch, or of another
// window/slot), -ENOMEM. A failure discards the batch.
int wm_batch_feed(wm_batch *b, const wm_msg *m, bool *discarded);

// The caller refused a first message (not the client's window, say): drop
// the batch's continuations that follow.
void wm_batch_refuse(wm_batch *b, const wm_msg *m);

// Drop the batch being put together, if any (another message came in its
// middle, the client is gone). Returns whether there was one.
bool wm_batch_discard(wm_batch *b);

// After WM_BATCH_DONE, once used: free it.
void wm_batch_clear(wm_batch *b);
