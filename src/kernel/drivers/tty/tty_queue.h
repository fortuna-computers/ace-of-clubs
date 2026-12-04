// Input queue: a ring buffer of bytes waiting for readers.
// Pure logic (no ESP-IDF, no locking), so it can be tested on the host;
// the caller serializes access.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TTY_QUEUE_SIZE 1024

typedef struct {
    char data[TTY_QUEUE_SIZE];
    size_t head;    // index of the oldest byte
    size_t count;   // bytes stored
} tty_queue_t;

void tty_queue_init(tty_queue_t *q);

// Store all len bytes, or none if they don't fit (so a line is never cut).
bool tty_queue_put(tty_queue_t *q, const char *bytes, size_t len);

// Move up to len bytes into buf, stopping after a '\n' if stop_at_newline.
// Returns the number of bytes moved.
size_t tty_queue_get(tty_queue_t *q, char *buf, size_t len, bool stop_at_newline);

size_t tty_queue_count(const tty_queue_t *q);
