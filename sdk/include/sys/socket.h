// BSD sockets for programs (task 8.8; DECISIONS 2026-12-06 "Socket API for
// programs (8.8)"). The toolchain has none. The kernel runs them on lwIP,
// ESP-IDF's TCP/IP stack, and these structs and numbers are lwIP's own
// (4.4BSD layout: a length byte, then a 1-byte family), so they pass
// through unchanged. Setting sa_len/sin_len is not needed.
//
// A socket is a file descriptor: read(), write(), close(), poll(),
// select(), fcntl(), dup() and posix_spawn's stdio work on it; lseek()
// gives ESPIPE, fstat() S_IFSOCK. A socket call on another kind of fd
// gives ENOTSOCK.
//
// Families: AF_INET, AF_INET6 (no AF_UNIX, no socketpair()). Types:
// SOCK_STREAM (TCP), SOCK_DGRAM (UDP), SOCK_RAW (e.g. IPPROTO_ICMP; any
// program may open one). SOCK_NONBLOCK and SOCK_CLOEXEC may be or'ed into
// the type (SOCK_CLOEXEC changes nothing: there is no exec).
//
// Differences from Unix:
// - 16 sockets in the whole system (then ENFILE), within the 16 fds a
//   process has (EMFILE).
// - No SIGPIPE: a send or write to a connection the peer closed fails
//   (EPIPE, ECONNRESET or, from lwIP once the reset came, ENOTCONN) and the
//   program goes on, as if MSG_NOSIGNAL were always given.
// - A blocking call (accept, connect, recv, send...) ends on Ctrl-C or kill
//   like a blocked read. SO_RCVTIMEO/SO_SNDTIMEO give EAGAIN when they run
//   out.
// - bind(), connect() and sendto() accept an address length at least the
//   family's struct size.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t socklen_t;
typedef uint8_t sa_family_t;

struct sockaddr {
    uint8_t     sa_len;
    sa_family_t sa_family;
    char        sa_data[14];
};

// Room for any address (sockaddr_in or sockaddr_in6).
struct sockaddr_storage {
    uint8_t     ss_len;
    sa_family_t ss_family;
    char        ss_data1[2];
    uint32_t    ss_data2[3];
    uint32_t    ss_data3[3];
};

struct iovec {
    void  *iov_base;
    size_t iov_len;
};

struct msghdr {
    void         *msg_name;        // address (recvmsg: filled in)
    socklen_t     msg_namelen;
    struct iovec *msg_iov;
    int           msg_iovlen;
    void         *msg_control;     // ancillary data: none (lwIP's IP_PKTINFO is off)
    socklen_t     msg_controllen;
    int           msg_flags;       // recvmsg: MSG_TRUNC, MSG_CTRUNC
};

struct cmsghdr {
    socklen_t cmsg_len;     // bytes, this header included
    int       cmsg_level;
    int       cmsg_type;
};

#define CMSG_ALIGN(size) (((size) + sizeof(long) - 1U) & ~(sizeof(long) - 1U))
#define CMSG_FIRSTHDR(mhdr) \
    ((mhdr)->msg_controllen >= sizeof(struct cmsghdr) \
     ? (struct cmsghdr *)(mhdr)->msg_control : (struct cmsghdr *)NULL)
#define CMSG_NXTHDR(mhdr, cmsg) \
    (((cmsg) == NULL) ? CMSG_FIRSTHDR(mhdr) \
     : (((uint8_t *)(cmsg) + CMSG_ALIGN((cmsg)->cmsg_len) + CMSG_ALIGN(sizeof(struct cmsghdr)) \
         > (uint8_t *)((mhdr)->msg_control) + (mhdr)->msg_controllen) \
        ? (struct cmsghdr *)NULL \
        : (struct cmsghdr *)(void *)((uint8_t *)(cmsg) + CMSG_ALIGN((cmsg)->cmsg_len))))
#define CMSG_DATA(cmsg) ((void *)((uint8_t *)(cmsg) + CMSG_ALIGN(sizeof(struct cmsghdr))))
#define CMSG_SPACE(length) (CMSG_ALIGN(sizeof(struct cmsghdr)) + CMSG_ALIGN(length))
#define CMSG_LEN(length) (CMSG_ALIGN(sizeof(struct cmsghdr)) + (length))

struct linger {
    int l_onoff;    // linger on close
    int l_linger;   // seconds
};

#define SOCK_STREAM     1
#define SOCK_DGRAM      2
#define SOCK_RAW        3
#define SOCK_NONBLOCK   0x4000    // or'ed into socket()'s type: O_NONBLOCK
#define SOCK_CLOEXEC    0x40000   // accepted, changes nothing

#define AF_UNSPEC       0
#define AF_INET         2
#define AF_INET6        10
#define PF_UNSPEC       AF_UNSPEC
#define PF_INET         AF_INET
#define PF_INET6        AF_INET6

#define SOL_SOCKET      0xfff     // level of the SO_* options

#define SO_DEBUG        0x0001    // not implemented
#define SO_ACCEPTCONN   0x0002    // getsockopt: listen() was called
#define SO_REUSEADDR    0x0004
#define SO_KEEPALIVE    0x0008
#define SO_DONTROUTE    0x0010    // not implemented
#define SO_BROADCAST    0x0020
#define SO_LINGER       0x0080    // struct linger
#define SO_OOBINLINE    0x0100    // not implemented
#define SO_REUSEPORT    0x0200    // not implemented
#define SO_SNDBUF       0x1001    // not implemented
#define SO_RCVBUF       0x1002
#define SO_SNDTIMEO     0x1005    // struct timeval; kept by the kernel
#define SO_RCVTIMEO     0x1006    // struct timeval; kept by the kernel
#define SO_ERROR        0x1007    // getsockopt: the pending error, cleared
#define SO_TYPE         0x1008    // getsockopt: SOCK_STREAM...
#define SO_BINDTODEVICE 0x100b

#define MSG_PEEK        0x01      // read without taking
#define MSG_WAITALL     0x02      // recv: wait for the whole length
#define MSG_OOB         0x04      // not implemented
#define MSG_TRUNC       0x04      // recvmsg's msg_flags: datagram cut
#define MSG_CTRUNC      0x08      // recvmsg's msg_flags: control data cut
#define MSG_DONTWAIT    0x08      // this call only: don't wait (EAGAIN)
#define MSG_MORE        0x10      // TCP: more data follows
#define MSG_NOSIGNAL    0x20      // accepted: there is never a SIGPIPE

#define SHUT_RD         0
#define SHUT_WR         1
#define SHUT_RDWR       2

#define SOMAXCONN       255       // largest listen() backlog

int socket(int domain, int type, int protocol);
int bind(int s, const struct sockaddr *addr, socklen_t len);
int listen(int s, int backlog);
int accept(int s, struct sockaddr *addr, socklen_t *len);
int connect(int s, const struct sockaddr *addr, socklen_t len);
int shutdown(int s, int how);
ssize_t send(int s, const void *buf, size_t len, int flags);
ssize_t recv(int s, void *buf, size_t len, int flags);
ssize_t sendto(int s, const void *buf, size_t len, int flags,
               const struct sockaddr *to, socklen_t tolen);
ssize_t recvfrom(int s, void *buf, size_t len, int flags,
                 struct sockaddr *from, socklen_t *fromlen);
ssize_t sendmsg(int s, const struct msghdr *msg, int flags);
ssize_t recvmsg(int s, struct msghdr *msg, int flags);
int getsockopt(int s, int level, int name, void *value, socklen_t *len);
int setsockopt(int s, int level, int name, const void *value, socklen_t len);
int getsockname(int s, struct sockaddr *addr, socklen_t *len);
int getpeername(int s, struct sockaddr *addr, socklen_t *len);

#ifdef __cplusplus
}
#endif
