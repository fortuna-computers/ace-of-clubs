#include "pty_ring.h"

void pty_ring_init(pty_ring_t *r, char *data, size_t size)
{
    r->data = data;
    r->size = size;
    r->head = 0;
    r->count = 0;
}

size_t pty_ring_put(pty_ring_t *r, const char *bytes, size_t len)
{
    size_t n = len < r->size - r->count ? len : r->size - r->count;
    for (size_t i = 0; i < n; i++)
        r->data[(r->head + r->count + i) % r->size] = bytes[i];
    r->count += n;
    return n;
}

size_t pty_ring_get(pty_ring_t *r, char *buf, size_t len)
{
    size_t n = len < r->count ? len : r->count;
    for (size_t i = 0; i < n; i++)
        buf[i] = r->data[(r->head + i) % r->size];
    r->head = (r->head + n) % r->size;
    r->count -= n;
    return n;
}

size_t pty_ring_count(const pty_ring_t *r)
{
    return r->count;
}

size_t pty_ring_free(const pty_ring_t *r)
{
    return r->size - r->count;
}
