#include "pcm_ring.h"

bool pcm_ring_init(pcm_ring_t *r, int16_t *buf, uint32_t frames)
{
    if (buf == NULL || frames == 0 || (frames & (frames - 1)) != 0)
        return false;
    r->buf = buf;
    r->frames = frames;
    r->head = r->tail = 0;
    return true;
}

void pcm_ring_reset(pcm_ring_t *r)
{
    __atomic_store_n(&r->tail, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&r->head, 0, __ATOMIC_RELEASE);
}

size_t pcm_ring_queued(const pcm_ring_t *r)
{
    uint32_t h = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE);
    uint32_t t = __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE);
    return h - t;
}

size_t pcm_ring_space(const pcm_ring_t *r)
{
    return r->frames - pcm_ring_queued(r);
}

size_t pcm_ring_push(pcm_ring_t *r, const int16_t *src, size_t n)
{
    uint32_t h = r->head;   // only the producer writes it
    size_t space = pcm_ring_space(r);
    if (n > space)
        n = space;
    for (size_t i = 0; i < n; i++) {
        uint32_t idx = (h + (uint32_t)i) & (r->frames - 1);
        r->buf[2 * idx] = src[2 * i];
        r->buf[2 * idx + 1] = src[2 * i + 1];
    }
    __atomic_store_n(&r->head, h + (uint32_t)n, __ATOMIC_RELEASE);
    return n;
}

size_t pcm_ring_pop_add(pcm_ring_t *r, int32_t *acc, size_t n)
{
    uint32_t t = r->tail;   // only the consumer writes it
    size_t have = pcm_ring_queued(r);
    if (n > have)
        n = have;
    if (n == 0)
        return 0;   // no store: a reset by close/open may have run since the load of t
    for (size_t i = 0; i < n; i++) {
        uint32_t idx = (t + (uint32_t)i) & (r->frames - 1);
        acc[2 * i] += r->buf[2 * idx];
        acc[2 * i + 1] += r->buf[2 * idx + 1];
    }
    __atomic_store_n(&r->tail, t + (uint32_t)n, __ATOMIC_RELEASE);
    return n;
}
