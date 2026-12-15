// Socket files (task 8.8): an fd on an lwIP socket (net.h). lwIP's socket
// is always non-blocking; the file keeps the program's O_NONBLOCK and its
// SO_RCVTIMEO/SO_SNDTIMEO, and a call that would block tries again every
// 10 ms, asking the wait check (file_set_wait_check) before each try, so
// Ctrl-C and kill reach it. lwIP has no hook to wake a waiter, hence the
// steps (DECISIONS 2026-12-06, plan 8.8).
//
// A TCP socket may carry a TLS session (task 8.11, net.h's net_tls_*):
// once its handshake is done, reads, writes and poll go through it. The
// session's calls never wait either; the same loop serves them.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

#include <stdio.h>

#define WAIT_STEP pdMS_TO_TICKS(10)

// One try at a call that may have to wait: its result, -EAGAIN for "not
// now".
typedef ssize_t (*attempt_t)(int s, void *ctx);

static bool is_nonblock(const file_t *f)
{
    return (__atomic_load_n(&f->u.sock.flags, __ATOMIC_RELAXED) & O_NONBLOCK) != 0;
}

// The TLS session I/O goes through, or NULL (none, or still in its
// handshake).
static net_tls_t *tls_of(const file_t *f)
{
    return __atomic_load_n(&f->u.sock.tls_ready, __ATOMIC_ACQUIRE) ? f->u.sock.tls : NULL;
}

// Try until attempt says something else than -EAGAIN, waiting WAIT_STEP
// between tries. -EAGAIN at once when nonblock, or once the send/receive
// timeout runs out; -EINTR when the wait check says stop.
static ssize_t wait_for(file_t *f, bool send, bool nonblock, attempt_t attempt, void *ctx)
{
    unsigned ms = __atomic_load_n(&f->u.sock.timeout_ms[send], __ATOMIC_RELAXED);
    TickType_t limit = ms == 0 ? portMAX_DELAY : pdMS_TO_TICKS(ms) + 1;
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        if (!file_wait_go_on())
            return -EINTR;
        ssize_t n = attempt(f->u.sock.s, ctx);
        if (n != -EAGAIN || nonblock)
            return n;
        if (limit != portMAX_DELAY && xTaskGetTickCount() - start >= limit)
            return -EAGAIN;
        vTaskDelay(WAIT_STEP);
    }
}

typedef struct {
    net_tls_t *tls;        // set: the session's read and write instead
    void *buf;
    size_t len;
    int flags;
    struct sockaddr *addr;
    uint32_t addrlen;      // send: the address's length
    uint32_t *addrlen_io;  // receive: in and out
} transfer_t;

static ssize_t try_send(int s, void *ctx)
{
    transfer_t *t = ctx;
    if (t->tls != NULL)
        return net_tls_write(t->tls, t->buf, t->len);
    return net_sock_sendto(s, t->buf, t->len, t->flags, t->addr, t->addrlen);
}

static ssize_t try_recv(int s, void *ctx)
{
    transfer_t *t = ctx;
    if (t->tls != NULL)
        return net_tls_read(t->tls, t->buf, t->len);
    return net_sock_recvfrom(s, t->buf, t->len, t->flags, t->addr, t->addrlen_io);
}

// What the kernel handles itself, not lwIP: waiting.
#define OUR_FLAGS (MSG_DONTWAIT | MSG_WAITALL | MSG_NOSIGNAL)
// What a TLS socket takes: the stream is the session's, not lwIP's.
#define TLS_FLAGS (MSG_DONTWAIT | MSG_NOSIGNAL)

// Whether a send or receive with these flags and address may go through
// session tls: 0 or -errno.
static int tls_check(const net_tls_t *tls, int flags, const void *addr)
{
    if (tls == NULL)
        return 0;
    if (flags & ~TLS_FLAGS)
        return -EOPNOTSUPP;
    return addr != NULL ? -EISCONN : 0;
}

static ssize_t send_all(file_t *f, transfer_t *tp, size_t len, const void *buf, bool nonblock);

ssize_t file_sock_send(file_t *f, const void *buf, size_t len, int flags,
                       const struct sockaddr *to, uint32_t tolen)
{
    bool dontwait = (flags & MSG_DONTWAIT) != 0;
    bool nonblock = dontwait || is_nonblock(f);
    transfer_t t = { .tls = tls_of(f), .flags = flags & ~OUR_FLAGS,
                     .addr = (struct sockaddr *)to, .addrlen = tolen };
    int err = tls_check(t.tls, flags, to);
    if (err != 0)
        return err;
    // One writer at a time on a TLS session, for the whole send (a record
    // sealed by one try must be finished by the same caller). Nonblocking
    // callers do not wait for it.
    if (t.tls != NULL) {
        while (!net_tls_write_lock(t.tls, nonblock ? 0 : 10)) {
            if (nonblock)
                return -EAGAIN;
            if (!file_wait_go_on())
                return -EINTR;
        }
    }
    ssize_t r = send_all(f, &t, len, buf, nonblock);
    if (t.tls != NULL)
        net_tls_write_unlock(t.tls);
    return r;
}

static ssize_t send_all(file_t *f, transfer_t *tp, size_t len, const void *buf, bool nonblock)
{
    transfer_t t = *tp;
    size_t done = 0;
    do {
        t.buf = (char *)buf + done;
        t.len = len - done;
        ssize_t n = wait_for(f, true, nonblock, try_send, &t);
        if (n < 0)
            return done > 0 ? (ssize_t)done : n;
        done += (size_t)n;
    } while (done < len && f->u.sock.stream && !nonblock);
    return (ssize_t)done;
}

ssize_t file_sock_recv(file_t *f, void *buf, size_t len, int flags,
                       struct sockaddr *from, uint32_t *fromlen)
{
    bool nonblock = (flags & MSG_DONTWAIT) || is_nonblock(f);
    bool all = (flags & MSG_WAITALL) && f->u.sock.stream && !(flags & MSG_PEEK);
    transfer_t t = { .tls = tls_of(f), .flags = flags & ~OUR_FLAGS, .addr = from,
                     .addrlen_io = fromlen };
    int err = tls_check(t.tls, flags, from);
    if (err != 0)
        return err;
    size_t done = 0;
    do {
        t.buf = (char *)buf + done;
        t.len = len - done;
        ssize_t n = wait_for(f, false, nonblock, try_recv, &t);
        if (n < 0)
            return done > 0 ? (ssize_t)done : n;
        if (n == 0)
            break;   // end of stream
        done += (size_t)n;
    } while (all && done < len);
    return (ssize_t)done;
}

typedef struct {
    void *msg;
    int flags;
} message_t;

static ssize_t try_sendmsg(int s, void *ctx)
{
    message_t *m = ctx;
    return net_sock_sendmsg(s, m->msg, m->flags);
}

static ssize_t try_recvmsg(int s, void *ctx)
{
    message_t *m = ctx;
    return net_sock_recvmsg(s, m->msg, m->flags);
}

// One try's worth: no MSG_WAITALL gathering across tries.
ssize_t file_sock_sendmsg(file_t *f, const struct msghdr *msg, int flags)
{
    if (tls_of(f) != NULL)
        return -EOPNOTSUPP;
    message_t m = { (void *)msg, flags & ~OUR_FLAGS };
    return wait_for(f, true, (flags & MSG_DONTWAIT) || is_nonblock(f), try_sendmsg, &m);
}

ssize_t file_sock_recvmsg(file_t *f, struct msghdr *msg, int flags)
{
    if (tls_of(f) != NULL)
        return -EOPNOTSUPP;
    message_t m = { msg, flags & ~OUR_FLAGS };
    return wait_for(f, false, (flags & MSG_DONTWAIT) || is_nonblock(f), try_recvmsg, &m);
}

typedef struct {
    struct sockaddr *addr;
    uint32_t *len;
} accept_t;

static ssize_t try_accept(int s, void *ctx)
{
    accept_t *a = ctx;
    return net_sock_accept(s, a->addr, a->len);
}

int file_sock_accept(file_t *f, struct sockaddr *addr, uint32_t *len)
{
    accept_t a = { addr, len };
    return (int)wait_for(f, false, is_nonblock(f), try_accept, &a);
}

// Connected or failed: SO_ERROR says which.
static ssize_t try_connected(int s, void *ctx)
{
    (void)ctx;
    if (!(net_sock_poll(s, POLLOUT) & (POLLOUT | POLLERR | POLLHUP | POLLNVAL)))
        return -EAGAIN;
    return net_sock_error(s);
}

int file_sock_connect(file_t *f, const struct sockaddr *addr, uint32_t len)
{
    int err = net_sock_connect(f->u.sock.s, addr, len);
    if (err != -EINPROGRESS || is_nonblock(f))
        return err;
    err = (int)wait_for(f, true, false, try_connected, NULL);
    if (err == -EAGAIN)
        return -EINPROGRESS;   // SO_SNDTIMEO ran out: still going on, as on Linux
    // lwIP reports a reset in answer to the SYN as a reset; Unix calls it
    // refused.
    return err == -ECONNRESET ? -ECONNREFUSED : err;
}

void file_sock_set_timeout(file_t *f, bool send, unsigned ms)
{
    __atomic_store_n(&f->u.sock.timeout_ms[send], ms, __ATOMIC_RELAXED);
}

unsigned file_sock_timeout(const file_t *f, bool send)
{
    return __atomic_load_n(&f->u.sock.timeout_ms[send], __ATOMIC_RELAXED);
}

int file_sock_shutdown(file_t *f, int how)
{
    net_tls_t *tls = tls_of(f);
    if (tls != NULL && (how == SHUT_WR || how == SHUT_RDWR))
        net_tls_close_notify(tls);
    return net_sock_shutdown(f->u.sock.s, how);
}

typedef struct {
    net_tls_t *tls;
    char *err;
    size_t errlen;
} handshake_t;

static ssize_t try_handshake(int s, void *ctx)
{
    (void)s;
    handshake_t *h = ctx;
    return net_tls_handshake(h->tls, h->err, h->errlen);
}

int file_sock_tls_start(file_t *f, net_tls_t *tls, char *err, size_t errlen)
{
    struct sockaddr_storage peer;
    uint32_t len = sizeof peer;
    int r = 0;
    if (!f->u.sock.stream)
        r = -EINVAL;
    else if (net_sock_name(f->u.sock.s, true, (struct sockaddr *)&peer, &len) != 0)
        r = -ENOTCONN;
    if (r != 0) {
        net_tls_free(tls);
        return r;
    }
    // The file holds the session from now on, so a process ended during
    // the handshake frees it with its fds (sock_close).
    net_tls_t *none = NULL;
    if (!__atomic_compare_exchange_n(&f->u.sock.tls, &none, tls, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        net_tls_free(tls);
        return -EALREADY;
    }
    handshake_t h = { tls, err, errlen };
    r = (int)wait_for(f, false, false, try_handshake, &h);
    if (r == 0) {
        __atomic_store_n(&f->u.sock.tls_ready, true, __ATOMIC_RELEASE);
        return 0;
    }
    if (r == -EAGAIN) {   // the receive timeout ran out
        r = -ETIMEDOUT;
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "handshake timed out");
    } else if (r == -EINTR && err != NULL && errlen > 0) {
        snprintf(err, errlen, "interrupted");
    }
    __atomic_store_n(&f->u.sock.tls, NULL, __ATOMIC_RELEASE);
    net_tls_free(tls);
    return r;
}

int file_sock_tls_info(file_t *f, net_tls_info_t *info)
{
    net_tls_t *tls = tls_of(f);
    if (tls == NULL)
        return -EINVAL;
    net_tls_info(tls, info);
    return 0;
}

static ssize_t sock_read(file_t *f, void *buf, size_t len)
{
    return file_sock_recv(f, buf, len, 0, NULL, NULL);
}

static ssize_t sock_write(file_t *f, const void *buf, size_t len)
{
    return file_sock_send(f, buf, len, 0, NULL, 0);
}

static off_t sock_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int sock_close(file_t *f)
{
    net_tls_t *tls = f->u.sock.tls;
    if (tls != NULL) {
        if (f->u.sock.tls_ready)
            net_tls_close_notify(tls);
        net_tls_free(tls);
    }
    return net_sock_close(f->u.sock.s);
}

static int sock_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFSOCK | 0666;
    st->st_nlink = 1;
    return 0;
}

// With TLS, bytes already decrypted are readable too. A readable socket
// may hold only part of a record, so a read can still say -EAGAIN.
static short sock_poll(file_t *f)
{
    short r = net_sock_poll(f->u.sock.s, POLLIN | POLLOUT);
    net_tls_t *tls = tls_of(f);
    if (tls != NULL && net_tls_pending(tls) > 0)
        r |= POLLIN;
    return r;
}

static int sock_flags(const file_t *f)
{
    return O_RDWR | (__atomic_load_n(&f->u.sock.flags, __ATOMIC_RELAXED) & O_NONBLOCK);
}

static void sock_set_nonblock(file_t *f, bool on)
{
    if (on)
        __atomic_or_fetch(&f->u.sock.flags, O_NONBLOCK, __ATOMIC_RELAXED);
    else
        __atomic_and_fetch(&f->u.sock.flags, ~O_NONBLOCK, __ATOMIC_RELAXED);
}

static const file_ops_t sock_ops = {
    .read = sock_read, .write = sock_write, .lseek = sock_lseek,
    .close = sock_close, .stat = sock_stat, .poll = sock_poll,
    .flags = sock_flags, .set_nonblock = sock_set_nonblock, .tty = false,
};

int file_open_sock(int s, bool nonblock, file_t **out)
{
    int type = 0;
    uint32_t len = sizeof type;
    int err = net_sock_getopt(s, SOL_SOCKET, SO_TYPE, &type, &len);
    if (err != 0)
        return err;
    file_t *f = file_new(&sock_ops);
    if (f == NULL)
        return -ENOMEM;
    f->u.sock.s = s;
    f->u.sock.flags = nonblock ? O_NONBLOCK : 0;
    f->u.sock.stream = type == SOCK_STREAM;
    *out = f;
    return 0;
}

int file_sock(const file_t *f)
{
    return f->ops == &sock_ops ? f->u.sock.s : -1;
}
