// A pipe's buffer and the state of its two ends: plain C with no waiting
// and no locks, so it runs in host tests. file_pipe.c adds the lock and
// the waits. Private to the file module.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// Writes up to this size go in whole or wait (POSIX's PIPE_BUF): two
// processes writing short lines to one pipe never mix them.
#define PIPE_BUF_ATOMIC 512

typedef struct {
    char *data;
    size_t size;
    size_t head;          // where the oldest byte is
    size_t count;         // bytes waiting to be read
    bool reader_open;     // false once the read end is closed
    bool writer_open;     // false once the write end is closed
} pipe_buf_t;

// An empty pipe on data (size bytes), both ends open.
void pipe_buf_init(pipe_buf_t *p, char *data, size_t size);

// Take up to len bytes. Returns the bytes taken (> 0); 0 when len is 0, or
// at end of file (empty and the write end closed); -EAGAIN when empty and
// the write end open (the caller waits).
ssize_t pipe_buf_read(pipe_buf_t *p, void *buf, size_t len);

// Put up to len bytes. Returns the bytes put (> 0; all of them when len is
// at most PIPE_BUF_ATOMIC); 0 when len is 0; -EPIPE when the read end is
// closed; -EAGAIN when there is no room (the caller waits).
ssize_t pipe_buf_write(pipe_buf_t *p, const void *buf, size_t len);

// What one end is ready for, in poll() bits (<poll.h>). The read end:
// POLLIN with bytes waiting, POLLHUP once the write end is closed. The
// write end: POLLOUT with room for PIPE_BUF_ATOMIC bytes, or once the read
// end is closed (a write then fails at once), with POLLERR.
short pipe_buf_poll(const pipe_buf_t *p, bool reader);
