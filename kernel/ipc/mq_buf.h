// A message queue's messages and the rules for names and sizes: plain C
// with no waiting and no locks, so it runs in host tests. ipc_mq.c adds
// the table, the lock and the waits. Private to the ipc module.
#pragma once

#include <stddef.h>
#include <sys/types.h>

// Messages, oldest first, in maxmsg slots of msgsize bytes (each with its
// length in front).
typedef struct {
    char *data;
    size_t maxmsg;
    size_t msgsize;
    size_t head;      // slot of the oldest message
    size_t count;     // messages waiting
} mq_buf_t;

// Bytes of storage a queue of maxmsg messages of msgsize bytes needs.
size_t mq_buf_bytes(size_t maxmsg, size_t msgsize);

// An empty queue on data (mq_buf_bytes(maxmsg, msgsize) bytes).
void mq_buf_init(mq_buf_t *b, char *data, size_t maxmsg, size_t msgsize);

// Add one message of len bytes (0 is allowed). Returns 0; -EMSGSIZE when
// len is over msgsize; -EAGAIN when the queue is full (the caller waits).
int mq_buf_put(mq_buf_t *b, const void *msg, size_t len);

// Take the oldest message into buf (room for len bytes). Returns its
// length; -EMSGSIZE when len is under msgsize (POSIX: the buffer must fit
// any message), the message stays; -EAGAIN when empty (the caller waits).
ssize_t mq_buf_take(mq_buf_t *b, void *buf, size_t len);

// A queue name: "/" and 1 to IPC_MQ_NAME_MAX characters with no "/", not
// "." or "..". Returns 0, -EINVAL, or -ENAMETOOLONG.
int mq_check_name(const char *name);

// The sizes asked for at creation: 1 to IPC_MQ_MAXMSG_MAX messages of 1 to
// IPC_MQ_MSGSIZE_MAX bytes. Returns 0 or -EINVAL.
int mq_check_sizes(long maxmsg, long msgsize);
