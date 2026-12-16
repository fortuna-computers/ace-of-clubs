// The BSD socket calls programs get (task 8.8; sdk/include/sys/socket.h):
// a socket is an fd in the process's table on a socket file
// (file_open_sock), and the sockets themselves are lwIP's, through net.h.
// Name lookups and address text are in proc_netdb.c.
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>

#include "file.h"
#include "net.h"
#include "net_abi.h"
#include "proc_fd.h"
#include "proc_own.h"

// The SDK's headers say what net_sock.c checks lwIP's against.
NET_ABI_CHECK()
NET_ABI_SDK_CONSTANTS(NET_ABI_CHECK_CONSTANT)

static int fail(int err)
{
    errno = -err;
    return -1;
}

// The socket file at fd. NULL with *err -EBADF (not open) or -ENOTSOCK.
static file_t *sock_at(int fd, const char *call, int *err, proc_use_t *use)
{
    file_t *f = proc_file_at(fd, call, err, use);
    if (f != NULL && file_sock(f) < 0) {
        *err = -ENOTSOCK;
        return NULL;
    }
    return f;
}

// Put a new socket file on lwIP socket s in the lowest free fd. Returns
// the fd, or -errno (s closed).
static int add_socket(int s, bool nonblock)
{
    file_t *f;
    int err = file_open_sock(s, nonblock, &f);
    if (err != 0) {
        net_sock_close(s);
        return err;
    }
    proc_rec_t *rec = proc_lock_self();
    int fd = rec != NULL ? proc_fd_add(rec->fds, f) : -ESRCH;
    proc_unlock();
    if (fd < 0)
        file_close(f);
    return fd;
}

int proc_socket(int domain, int type, int protocol)
{
    bool nonblock = (type & SOCK_NONBLOCK) != 0;
    type &= ~(SOCK_NONBLOCK | SOCK_CLOEXEC);   // no exec: nothing to close on it
    if (domain != AF_INET && domain != AF_INET6)
        return fail(-EAFNOSUPPORT);
    int s = net_sock_open(domain, type, protocol);
    if (s < 0)
        return fail(s);
    int fd = add_socket(s, nonblock);
    return fd >= 0 ? fd : fail(fd);
}

// lwIP takes only the exact size of the family's address; Unix any length
// that holds it (programs often pass sizeof(struct sockaddr_storage)).
static int addr_len(const struct sockaddr *addr, socklen_t len, socklen_t *out)
{
    if (addr == NULL)
        return -EFAULT;
    if (len < offsetof(struct sockaddr, sa_data))
        return -EINVAL;
    socklen_t need = addr->sa_family == AF_INET ? sizeof(struct sockaddr_in)
                     : addr->sa_family == AF_INET6 ? sizeof(struct sockaddr_in6)
                     : len;
    if (len < need)
        return -EINVAL;
    *out = need;
    return 0;
}

int proc_bind(int fd, const struct sockaddr *addr, socklen_t len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "bind", &err, &use);
    if (f != NULL)
        err = addr_len(addr, len, &len);
    if (err == 0)
        err = net_sock_bind(file_sock(f), addr, len);
    return err == 0 ? 0 : fail(err);
}

int proc_listen(int fd, int backlog)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "listen", &err, &use);
    if (f != NULL)
        err = net_sock_listen(file_sock(f), backlog);
    return err == 0 ? 0 : fail(err);
}

// The new connection is blocking whatever the listener is, as on Linux.
int proc_accept(int fd, struct sockaddr *addr, socklen_t *len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "accept", &err, &use);
    if (f == NULL)
        return fail(err);
    int s = file_sock_accept(f, addr, len);
    if (s < 0)
        return fail(s);
    int got = add_socket(s, false);
    return got >= 0 ? got : fail(got);
}

int proc_connect(int fd, const struct sockaddr *addr, socklen_t len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "connect", &err, &use);
    if (f != NULL)
        err = addr_len(addr, len, &len);
    if (err == 0)
        err = file_sock_connect(f, addr, len);
    return err == 0 ? 0 : fail(err);
}

int proc_shutdown(int fd, int how)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "shutdown", &err, &use);
    if (f != NULL)
        err = file_sock_shutdown(f, how);
    return err == 0 ? 0 : fail(err);
}

ssize_t proc_sendto(int fd, const void *buf, size_t len, int flags,
                    const struct sockaddr *to, socklen_t tolen)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "send", &err, &use);
    if (f != NULL && to != NULL)
        err = addr_len(to, tolen, &tolen);
    if (err != 0)
        return fail(err);
    ssize_t n = file_sock_send(f, buf, len, flags, to, tolen);
    return n >= 0 ? n : fail((int)n);
}

ssize_t proc_send(int fd, const void *buf, size_t len, int flags)
{
    return proc_sendto(fd, buf, len, flags, NULL, 0);
}

ssize_t proc_recvfrom(int fd, void *buf, size_t len, int flags,
                      struct sockaddr *from, socklen_t *fromlen)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "recv", &err, &use);
    if (f == NULL)
        return fail(err);
    if (from == NULL)
        fromlen = NULL;
    ssize_t n = file_sock_recv(f, buf, len, flags, from, fromlen);
    return n >= 0 ? n : fail((int)n);
}

ssize_t proc_recv(int fd, void *buf, size_t len, int flags)
{
    return proc_recvfrom(fd, buf, len, flags, NULL, NULL);
}

ssize_t proc_sendmsg(int fd, const struct msghdr *msg, int flags)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "sendmsg", &err, &use);
    if (f == NULL)
        return fail(err);
    if (msg == NULL)
        return fail(-EFAULT);
    struct msghdr m = *msg;   // the address length made lwIP's, as sendto's
    if (m.msg_name != NULL && (err = addr_len(m.msg_name, m.msg_namelen, &m.msg_namelen)) != 0)
        return fail(err);
    ssize_t n = file_sock_sendmsg(f, &m, flags);
    return n >= 0 ? n : fail((int)n);
}

ssize_t proc_recvmsg(int fd, struct msghdr *msg, int flags)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "recvmsg", &err, &use);
    if (f == NULL)
        return fail(err);
    if (msg == NULL)
        return fail(-EFAULT);
    ssize_t n = file_sock_recvmsg(f, msg, flags);
    return n >= 0 ? n : fail((int)n);
}

static bool is_timeout(int level, int name)
{
    return level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO);
}

// SO_RCVTIMEO and SO_SNDTIMEO are the kernel's (file_sock_set_timeout):
// lwIP's socket never waits. The rest is lwIP's.
int proc_getsockopt(int fd, int level, int name, void *value, socklen_t *len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "getsockopt", &err, &use);
    if (f == NULL)
        return fail(err);
    if (value == NULL || len == NULL)
        return fail(-EFAULT);
    if (!is_timeout(level, name)) {
        err = net_sock_getopt(file_sock(f), level, name, value, len);
        return err == 0 ? 0 : fail(err);
    }
    if (*len < sizeof(struct timeval))
        return fail(-EINVAL);
    unsigned ms = file_sock_timeout(f, name == SO_SNDTIMEO);
    *(struct timeval *)value = (struct timeval){ .tv_sec = ms / 1000,
                                                 .tv_usec = (ms % 1000) * 1000 };
    *len = sizeof(struct timeval);
    return 0;
}

int proc_setsockopt(int fd, int level, int name, const void *value, socklen_t len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, "setsockopt", &err, &use);
    if (f == NULL)
        return fail(err);
    if (value == NULL)
        return fail(-EFAULT);
    if (!is_timeout(level, name)) {
        err = net_sock_setopt(file_sock(f), level, name, value, len);
        return err == 0 ? 0 : fail(err);
    }
    if (len < sizeof(struct timeval))
        return fail(-EINVAL);
    const struct timeval *tv = value;
    if (tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000)
        return fail(-EDOM);
    // Rounded up to the next ms; over ~49 days is no limit.
    uint64_t ms = (uint64_t)tv->tv_sec * 1000 + ((uint64_t)tv->tv_usec + 999) / 1000;
    file_sock_set_timeout(f, name == SO_SNDTIMEO, ms > UINT32_MAX ? 0 : (unsigned)ms);
    return 0;
}

static int name_of(int fd, bool peer, struct sockaddr *addr, socklen_t *len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = sock_at(fd, peer ? "getpeername" : "getsockname", &err, &use);
    if (f == NULL)
        return fail(err);
    if (addr == NULL || len == NULL)
        return fail(-EFAULT);
    err = net_sock_name(file_sock(f), peer, addr, len);
    return err == 0 ? 0 : fail(err);
}

int proc_getsockname(int fd, struct sockaddr *addr, socklen_t *len)
{
    return name_of(fd, false, addr, len);
}

int proc_getpeername(int fd, struct sockaddr *addr, socklen_t *len)
{
    return name_of(fd, true, addr, len);
}
