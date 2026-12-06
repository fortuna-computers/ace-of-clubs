// IPC: message queues for processes to talk to each other (task 6.3,
// DECISIONS 2026-12-06 "IPC message queues"; .claude/modules/kernel/ipc.md).
//
// A queue holds whole messages, oldest first. Each queue has a POSIX name
// ("/jobs") in one table for the whole system, listed as files in the
// read-only directory /mq (ipc_init mounts it; `rm /mq/jobs` unlinks). A
// queue lives while someone holds it: ipc_mq_open gives a holder,
// ipc_mq_release lets go, and the last release frees the queue and its
// messages. Unlinking only removes the name. Programs reach queues through
// fds (file_open_mq in file.h, the mq_* calls in proc).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define IPC_MQ_MAX 32               // queues in the system, unlinked ones still held included
#define IPC_MQ_NAME_MAX 31          // characters after the "/"
#define IPC_MQ_MAXMSG_DEFAULT 10    // messages a queue holds when not asked
#define IPC_MQ_MSGSIZE_DEFAULT 1024 // bytes in a message when not asked
#define IPC_MQ_MAXMSG_MAX 64
#define IPC_MQ_MSGSIZE_MAX 8192
#define IPC_MQ_PATH "/mq"           // where the names are listed

typedef struct ipc_mq ipc_mq_t;

// What a queue is like now, as mq_getattr and `ls /mq` show it.
typedef struct {
    char name[IPC_MQ_NAME_MAX + 2];   // "/jobs"; "" once unlinked
    long maxmsg;
    long msgsize;
    long curmsgs;                     // messages waiting
    int holders;                      // open fds on it, all processes
} ipc_mq_info_t;

// Set up the table and mount /mq. Call once at boot, after fs_mount_root.
// An error is logged; queues still work without /mq when the mount fails.
int ipc_init(void);

// Find the queue called name, or create it when oflag has O_CREAT (with
// maxmsg messages of msgsize bytes; 0 for both picks the defaults).
// O_CREAT | O_EXCL fails on an existing name. Other oflag bits are the
// caller's. Returns 0 and the queue (one new holder) in *out, or -EINVAL
// (a bad name or sizes), -ENAMETOOLONG, -ENOENT, -EEXIST, -ENOSPC
// (IPC_MQ_MAX queues exist), -ENOMEM.
int ipc_mq_open(const char *name, int oflag, long maxmsg, long msgsize, ipc_mq_t **out);

// One more holder of q (a dup'd fd, a child given the fd).
ipc_mq_t *ipc_mq_ref(ipc_mq_t *q);

// Let go of q; the last holder frees it and its messages.
void ipc_mq_release(ipc_mq_t *q);

// Remove name from the table. Holders keep using the queue. Returns 0, or
// -EINVAL, -ENAMETOOLONG, -ENOENT.
int ipc_mq_unlink(const char *name);

// Add a message of len bytes, waiting up to ticks for room (0: don't wait;
// portMAX_DELAY: no limit). Returns 0, -EMSGSIZE (len over the queue's
// message size) or -EAGAIN (still full).
int ipc_mq_send(ipc_mq_t *q, const void *msg, size_t len, unsigned ticks);

// Take the oldest message into buf (room for len bytes, at least the
// queue's message size), waiting up to ticks for one. Returns its length,
// -EMSGSIZE (buf too small) or -EAGAIN (still empty).
ssize_t ipc_mq_receive(ipc_mq_t *q, void *buf, size_t len, unsigned ticks);

// What q is like now.
void ipc_mq_info(ipc_mq_t *q, ipc_mq_info_t *out);

// The named queues, up to max of them, in table order. Returns how many.
size_t ipc_mq_list(ipc_mq_info_t *out, size_t max);

// The named queue called name, without becoming a holder. false: none.
bool ipc_mq_find_info(const char *name, ipc_mq_info_t *out);
