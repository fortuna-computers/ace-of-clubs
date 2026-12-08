// A pty's output buffer: a ring of bytes the slave side wrote and the
// master side has not read yet. Pure logic (no ESP-IDF, no locking), so it
// can be tested on the host; the caller serializes access.
#pragma once

#include <stddef.h>

typedef struct {
    char *data;     // size bytes, owned by the caller
    size_t size;
    size_t head;    // index of the oldest byte
    size_t count;   // bytes in use
} pty_ring_t;

void pty_ring_init(pty_ring_t *r, char *data, size_t size);

// Store as many of the len bytes as fit; returns how many.
size_t pty_ring_put(pty_ring_t *r, const char *bytes, size_t len);

// Move up to len bytes, oldest first, into buf; returns how many.
size_t pty_ring_get(pty_ring_t *r, char *buf, size_t len);

size_t pty_ring_count(const pty_ring_t *r);
size_t pty_ring_free(const pty_ring_t *r);
