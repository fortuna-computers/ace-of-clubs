#include "tty_queue.h"

void tty_queue_init(tty_queue_t *q)
{
    q->head = 0;
    q->count = 0;
}

bool tty_queue_put(tty_queue_t *q, const char *bytes, size_t len)
{
    if (len > TTY_QUEUE_SIZE - q->count)
        return false;
    for (size_t i = 0; i < len; i++)
        q->data[(q->head + q->count + i) % TTY_QUEUE_SIZE] = bytes[i];
    q->count += len;
    return true;
}

size_t tty_queue_get(tty_queue_t *q, char *buf, size_t len, bool stop_at_newline)
{
    size_t n = 0;
    while (n < len && q->count > 0) {
        char c = q->data[q->head];
        q->head = (q->head + 1) % TTY_QUEUE_SIZE;
        q->count--;
        buf[n++] = c;
        if (stop_at_newline && c == '\n')
            break;
    }
    return n;
}

size_t tty_queue_count(const tty_queue_t *q)
{
    return q->count;
}
