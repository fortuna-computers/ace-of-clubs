// A message queue's messages and its name and size rules. See mq_buf.h.
#include "mq_buf.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "ipc.h"

// Each slot: the message's length, then msgsize bytes.
typedef uint16_t msg_len_t;   // IPC_MQ_MSGSIZE_MAX fits

static size_t slot_size(const mq_buf_t *b)
{
    return sizeof(msg_len_t) + b->msgsize;
}

static char *slot(const mq_buf_t *b, size_t index)
{
    return b->data + (index % b->maxmsg) * slot_size(b);
}

size_t mq_buf_bytes(size_t maxmsg, size_t msgsize)
{
    return maxmsg * (sizeof(msg_len_t) + msgsize);
}

void mq_buf_init(mq_buf_t *b, char *data, size_t maxmsg, size_t msgsize)
{
    *b = (mq_buf_t){ .data = data, .maxmsg = maxmsg, .msgsize = msgsize };
}

int mq_buf_put(mq_buf_t *b, const void *msg, size_t len)
{
    if (len > b->msgsize)
        return -EMSGSIZE;
    if (b->count == b->maxmsg)
        return -EAGAIN;
    char *s = slot(b, b->head + b->count);
    msg_len_t n = (msg_len_t)len;
    memcpy(s, &n, sizeof n);
    if (len > 0)
        memcpy(s + sizeof n, msg, len);
    b->count++;
    return 0;
}

ssize_t mq_buf_take(mq_buf_t *b, void *buf, size_t len)
{
    if (len < b->msgsize)
        return -EMSGSIZE;
    if (b->count == 0)
        return -EAGAIN;
    const char *s = slot(b, b->head);
    msg_len_t n;
    memcpy(&n, s, sizeof n);
    if (n > 0)
        memcpy(buf, s + sizeof n, n);
    b->head = (b->head + 1) % b->maxmsg;
    b->count--;
    return n;
}

int mq_check_name(const char *name)
{
    if (name == NULL || name[0] != '/' || name[1] == '\0')
        return -EINVAL;
    const char *rest = name + 1;
    if (strchr(rest, '/') != NULL || strcmp(rest, ".") == 0 || strcmp(rest, "..") == 0)
        return -EINVAL;
    if (strlen(rest) > IPC_MQ_NAME_MAX)
        return -ENAMETOOLONG;
    return 0;
}

int mq_check_sizes(long maxmsg, long msgsize)
{
    if (maxmsg < 1 || maxmsg > IPC_MQ_MAXMSG_MAX)
        return -EINVAL;
    if (msgsize < 1 || msgsize > IPC_MQ_MSGSIZE_MAX)
        return -EINVAL;
    return 0;
}
