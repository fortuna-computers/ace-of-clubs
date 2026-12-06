// POSIX message queues for programs (task 6.3; DECISIONS 2026-12-06 "IPC
// message queues"). Ours: the toolchain has none, and ESP-IDF's rt
// component's is for kernel tasks.
//
// A queue holds whole messages, oldest first. mq_open("/jobs", O_CREAT |
// O_RDWR, 0666, NULL) creates one with room for 10 messages of up to 1 KB
// (or what a struct mq_attr asks: up to 64 messages of up to 8 KB); any
// process opening "/jobs" reaches the same queue. Names are "/" and up to
// 31 more characters with no "/", listed in the directory /mq
// (`ls /mq`, `rm /mq/jobs`). 32 queues may exist at once.
//
// Differences from POSIX:
// - mqd_t is a file descriptor: close() works, and read()/write() take
//   and add one message (read's buffer must fit the queue's message size).
// - A queue is freed with its messages when its last fd closes, also when
//   a program ends without closing it. mq_unlink() removes only the name.
// - Priority 0 only (MQ_PRIO_MAX is 1): others get EINVAL.
// - mq_notify() fails with ENOSYS; mq_open's mode is ignored.
// A blocked call still ends on Ctrl-C or kill (it fails with EINTR when
// the process is not ended).
#pragma once
#include <fcntl.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int mqd_t;

#define MQ_PRIO_MAX 1

struct mq_attr {
    long mq_flags;     // 0 or O_NONBLOCK
    long mq_maxmsg;    // messages the queue holds
    long mq_msgsize;   // bytes in its largest message
    long mq_curmsgs;   // messages waiting now
};

struct sigevent;

mqd_t mq_open(const char *name, int oflag, ...);
int mq_close(mqd_t mqdes);
int mq_unlink(const char *name);
int mq_send(mqd_t mqdes, const char *msg, size_t len, unsigned prio);
ssize_t mq_receive(mqd_t mqdes, char *buf, size_t len, unsigned *prio);
int mq_timedsend(mqd_t mqdes, const char *msg, size_t len, unsigned prio,
                 const struct timespec *abstime);
ssize_t mq_timedreceive(mqd_t mqdes, char *buf, size_t len, unsigned *prio,
                        const struct timespec *abstime);
int mq_getattr(mqd_t mqdes, struct mq_attr *attr);
int mq_setattr(mqd_t mqdes, const struct mq_attr *attr, struct mq_attr *old);
int mq_notify(mqd_t mqdes, const struct sigevent *notification);

#ifdef __cplusplus
}
#endif
