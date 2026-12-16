// The POSIX message queue calls programs get (<mqueue.h> in the SDK): an
// mqd_t is an fd in the process's table on a queue file (file_open_mq),
// and the queues themselves are the ipc module's.
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <stdarg.h>

#include "file.h"
#include "freertos/FreeRTOS.h"
#include "ipc.h"
#include "proc_fd.h"
#include "proc_own.h"
#include "proc_thread.h"

// ESP-IDF's rt component has a <mqueue.h> too, with mqd_t a pointer: make
// sure this is the SDK's.
_Static_assert(__builtin_types_compatible_p(mqd_t, int), "the SDK's <mqueue.h>");

static int fail(int err)
{
    errno = -err;
    return -1;
}

// The queue file at fd. -EBADF when fd is not open or not a queue.
static file_t *queue_at(mqd_t fd, const char *call, int *err, proc_use_t *use)
{
    file_t *f = proc_file_at(fd, call, err, use);
    if (f != NULL && file_mq(f) == NULL) {
        *err = -EBADF;
        return NULL;
    }
    return f;
}

mqd_t proc_mq_open(const char *name, int oflag, ...)
{
    long maxmsg = 0, msgsize = 0;
    if (oflag & O_CREAT) {
        va_list args;
        va_start(args, oflag);
        (void)va_arg(args, int);   // mode: no users, so ignored
        const struct mq_attr *attr = va_arg(args, const struct mq_attr *);
        va_end(args);
        if (attr != NULL) {
            maxmsg = attr->mq_maxmsg;
            msgsize = attr->mq_msgsize;
            if (maxmsg == 0 || msgsize == 0)
                return fail(-EINVAL);   // 0 means "the default" only to ipc_mq_open
        }
    }
    int access = oflag & O_ACCMODE;
    if (access != O_RDONLY && access != O_WRONLY && access != O_RDWR)
        return fail(-EINVAL);

    ipc_mq_t *q;
    int err = ipc_mq_open(name, oflag, maxmsg, msgsize, &q);
    if (err != 0)
        return fail(err);
    file_t *f;
    err = file_open_mq(q, oflag, &f);
    if (err != 0) {
        ipc_mq_release(q);
        return fail(err);
    }
    proc_rec_t *rec = proc_lock_self();
    int fd = rec != NULL ? proc_fd_add(rec->fds, f) : -ESRCH;
    proc_unlock();
    if (fd < 0) {
        file_close(f);
        return fail(fd);
    }
    return fd;
}

int proc_mq_unlink(const char *name)
{
    int err = ipc_mq_unlink(name);
    if (err != 0)
        return fail(err);
    file_poll_wake();   // a sole holder of a nameless queue sees POLLHUP
    return 0;
}

static int check_prio(unsigned prio)
{
    return prio < MQ_PRIO_MAX ? 0 : -EINVAL;
}

static int send(mqd_t fd, const char *msg, size_t len, unsigned prio, unsigned ticks)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = queue_at(fd, "mq_send", &err, &use);
    if (f == NULL)
        return fail(err);
    err = check_prio(prio);
    if (err == 0)
        err = file_mq_send(f, msg, len, ticks);
    return err == 0 ? 0 : fail(err);
}

static ssize_t receive(mqd_t fd, char *buf, size_t len, unsigned *prio, unsigned ticks)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = queue_at(fd, "mq_receive", &err, &use);
    if (f == NULL)
        return fail(err);
    ssize_t n = file_mq_receive(f, buf, len, ticks);
    if (n < 0)
        return fail((int)n);
    if (prio != NULL)
        *prio = 0;
    return n;
}

int proc_mq_send(mqd_t fd, const char *msg, size_t len, unsigned prio)
{
    return send(fd, msg, len, prio, portMAX_DELAY);
}

ssize_t proc_mq_receive(mqd_t fd, char *buf, size_t len, unsigned *prio)
{
    return receive(fd, buf, len, prio, portMAX_DELAY);
}

int proc_mq_timedsend(mqd_t fd, const char *msg, size_t len, unsigned prio,
                      const struct timespec *abstime)
{
    unsigned ticks;
    int err = proc_ticks_until(abstime, &ticks);
    return err == 0 ? send(fd, msg, len, prio, ticks) : fail(err);
}

ssize_t proc_mq_timedreceive(mqd_t fd, char *buf, size_t len, unsigned *prio,
                             const struct timespec *abstime)
{
    unsigned ticks;
    int err = proc_ticks_until(abstime, &ticks);
    return err == 0 ? receive(fd, buf, len, prio, ticks) : fail(err);
}

static void attr_of(file_t *f, struct mq_attr *out)
{
    ipc_mq_info_t info;
    ipc_mq_info(file_mq(f), &info);
    out->mq_flags = file_mq_flags(f) & O_NONBLOCK;
    out->mq_maxmsg = info.maxmsg;
    out->mq_msgsize = info.msgsize;
    out->mq_curmsgs = info.curmsgs;
}

int proc_mq_getattr(mqd_t fd, struct mq_attr *attr)
{
    if (attr == NULL)
        return fail(-EFAULT);
    int err;
    PROC_USE use = { 0 };
    file_t *f = queue_at(fd, "mq_getattr", &err, &use);
    if (f == NULL)
        return fail(err);
    attr_of(f, attr);
    return 0;
}

// Only O_NONBLOCK can change; the other fields are ignored, as POSIX says.
int proc_mq_setattr(mqd_t fd, const struct mq_attr *attr, struct mq_attr *old)
{
    if (attr == NULL)
        return fail(-EFAULT);
    if (attr->mq_flags & ~(long)O_NONBLOCK)
        return fail(-EINVAL);
    int err;
    PROC_USE use = { 0 };
    file_t *f = queue_at(fd, "mq_setattr", &err, &use);
    if (f == NULL)
        return fail(err);
    if (old != NULL)
        attr_of(f, old);
    file_mq_set_nonblock(f, (attr->mq_flags & O_NONBLOCK) != 0);
    return 0;
}

// No signal handlers to deliver a notification to.
int proc_mq_notify(mqd_t fd, const struct sigevent *notification)
{
    (void)fd;
    (void)notification;
    return fail(-ENOSYS);
}
