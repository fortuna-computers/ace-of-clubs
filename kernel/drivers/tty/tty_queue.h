// Input queue: a ring buffer of bytes waiting for readers, plus end-of-file
// marks (Ctrl-D in canonical mode). A mark takes one slot of its own.
// Pure logic (no ESP-IDF, no locking), so it can be tested on the host;
// the caller serializes access.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TTY_QUEUE_SIZE 1024

typedef struct {
    char data[TTY_QUEUE_SIZE];
    uint8_t is_mark[TTY_QUEUE_SIZE / 8];   // one bit per slot: an end-of-file mark
    size_t head;    // index of the oldest slot
    size_t count;   // slots in use
} tty_queue_t;

void tty_queue_init(tty_queue_t *q);

// Store all len bytes, followed by an end-of-file mark if end_of_file, or
// nothing if they don't fit (so a line is never cut).
bool tty_queue_put(tty_queue_t *q, const char *bytes, size_t len, bool end_of_file);

// Move up to len bytes into buf, stopping after a '\n' if stop_at_newline.
// A mark ends the read: right after text that has no '\n' (Ctrl-D on a
// half-typed line) it is taken along with that text; met first, it is taken
// alone and *end_of_file is set. Returns the number of bytes moved.
size_t tty_queue_get(tty_queue_t *q, char *buf, size_t len, bool stop_at_newline,
                     bool *end_of_file);

// Slots in use, marks included.
size_t tty_queue_count(const tty_queue_t *q);
