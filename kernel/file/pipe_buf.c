// A pipe's ring buffer. See pipe_buf.h.
#include "pipe_buf.h"

#include <errno.h>
#include <poll.h>
#include <string.h>

void pipe_buf_init(pipe_buf_t *p, char *data, size_t size)
{
    *p = (pipe_buf_t){ .data = data, .size = size, .reader_open = true, .writer_open = true };
}

static size_t min(size_t a, size_t b)
{
    return a < b ? a : b;
}

ssize_t pipe_buf_read(pipe_buf_t *p, void *buf, size_t len)
{
    if (len == 0)
        return 0;
    if (p->count == 0)
        return p->writer_open ? -EAGAIN : 0;
    size_t n = min(len, p->count);
    size_t first = min(n, p->size - p->head);   // up to the buffer's end
    memcpy(buf, p->data + p->head, first);
    memcpy((char *)buf + first, p->data, n - first);
    p->head = (p->head + n) % p->size;
    p->count -= n;
    return (ssize_t)n;
}

ssize_t pipe_buf_write(pipe_buf_t *p, const void *buf, size_t len)
{
    if (len == 0)
        return 0;
    if (!p->reader_open)
        return -EPIPE;
    size_t room = p->size - p->count;
    if (room == 0 || (len <= PIPE_BUF_ATOMIC && room < len))
        return -EAGAIN;
    size_t n = min(len, room);
    size_t tail = (p->head + p->count) % p->size;
    size_t first = min(n, p->size - tail);
    memcpy(p->data + tail, buf, first);
    memcpy(p->data, (const char *)buf + first, n - first);
    p->count += n;
    return (ssize_t)n;
}

short pipe_buf_poll(const pipe_buf_t *p, bool reader)
{
    short ready = 0;
    if (reader) {
        if (p->count > 0)
            ready |= POLLIN;
        if (!p->writer_open)
            ready |= POLLHUP;
    } else if (!p->reader_open) {
        ready |= POLLOUT | POLLERR;
    } else if (p->size - p->count >= PIPE_BUF_ATOMIC) {
        ready |= POLLOUT;
    }
    return ready;
}
