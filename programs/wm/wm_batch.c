// Batch assembly (wm_batch.h).
#include "wm_batch.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

void wm_batch_clear(wm_batch *b)
{
    free(b->buf);
    *b = (wm_batch){ 0 };
}

bool wm_batch_discard(wm_batch *b)
{
    bool had = b->type != 0;
    wm_batch_clear(b);
    return had;
}

void wm_batch_refuse(wm_batch *b, const wm_msg *m)
{
    wm_batch_clear(b);
    b->skipping = (m->chunk.flags & WM_CHUNK_MORE) != 0;
}

static int fail(wm_batch *b, int err)
{
    wm_batch_clear(b);
    return err;
}

// Whole once the last message came; the lengths must agree with that.
static int check_end(wm_batch *b, const wm_msg *m)
{
    bool more = (m->chunk.flags & WM_CHUNK_MORE) != 0;
    if (more == (b->have == b->total))
        return fail(b, -EINVAL);
    return more ? WM_BATCH_MORE : WM_BATCH_DONE;
}

int wm_batch_feed(wm_batch *b, const wm_msg *m, bool *discarded)
{
    *discarded = false;
    if (m->chunk.flags & WM_CHUNK_CONT) {
        if (b->skipping) {
            if (!(m->chunk.flags & WM_CHUNK_MORE))
                b->skipping = false;
            return WM_BATCH_SKIPPED;
        }
        if (b->type == 0)
            return -EPROTO;
        if (b->type != m->type || b->id != m->id)
            return fail(b, -EPROTO);
        if (m->chunk.len > b->total - b->have)
            return fail(b, -EINVAL);
        memcpy(b->buf + WM_BATCH_HEADROOM + b->have, m->chunk.data, m->chunk.len);
        b->have += (uint32_t)m->chunk.len;
        return check_end(b, m);
    }

    *discarded = wm_batch_discard(b);
    if (m->chunk.total > WM_BATCH_MAX) {
        wm_batch_refuse(b, m);
        return -EMSGSIZE;
    }
    if (m->chunk.total == 0 || m->chunk.len > m->chunk.total) {
        wm_batch_refuse(b, m);
        return -EINVAL;
    }
    b->buf = malloc(WM_BATCH_HEADROOM + m->chunk.total);
    if (b->buf == NULL) {
        wm_batch_refuse(b, m);
        return -ENOMEM;
    }
    b->type = m->type;
    b->id = m->id;
    b->req = m->req;
    b->total = m->chunk.total;
    b->have = (uint32_t)m->chunk.len;
    memcpy(b->buf + WM_BATCH_HEADROOM, m->chunk.data, m->chunk.len);
    int r = check_end(b, m);
    if (r < 0)
        b->skipping = (m->chunk.flags & WM_CHUNK_MORE) != 0;
    return r;
}
