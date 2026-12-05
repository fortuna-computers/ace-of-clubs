#include "tty_queue.h"

static bool slot_is_mark(const tty_queue_t *q, size_t i)
{
    return q->is_mark[i / 8] & (1u << (i % 8));
}

static void set_slot(tty_queue_t *q, size_t i, char c, bool mark)
{
    q->data[i] = c;
    if (mark)
        q->is_mark[i / 8] |= (uint8_t)(1u << (i % 8));
    else
        q->is_mark[i / 8] &= (uint8_t)~(1u << (i % 8));
}

static void drop_head(tty_queue_t *q)
{
    q->head = (q->head + 1) % TTY_QUEUE_SIZE;
    q->count--;
}

void tty_queue_init(tty_queue_t *q)
{
    q->head = 0;
    q->count = 0;
}

bool tty_queue_put(tty_queue_t *q, const char *bytes, size_t len, bool end_of_file)
{
    size_t slots = len + (end_of_file ? 1 : 0);
    if (slots > TTY_QUEUE_SIZE - q->count)
        return false;
    for (size_t i = 0; i < len; i++)
        set_slot(q, (q->head + q->count + i) % TTY_QUEUE_SIZE, bytes[i], false);
    if (end_of_file)
        set_slot(q, (q->head + q->count + len) % TTY_QUEUE_SIZE, 0, true);
    q->count += slots;
    return true;
}

size_t tty_queue_get(tty_queue_t *q, char *buf, size_t len, bool stop_at_newline,
                     bool *end_of_file)
{
    size_t n = 0;
    *end_of_file = false;
    while (q->count > 0) {
        if (slot_is_mark(q, q->head)) {
            // A mark after a '\n' belongs to the next read: Ctrl-D on an
            // empty line.
            if (n == 0) {
                *end_of_file = true;
                drop_head(q);
            } else if (buf[n - 1] != '\n') {
                drop_head(q);
            }
            break;
        }
        if (n == len)
            break;
        char c = q->data[q->head];
        drop_head(q);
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
