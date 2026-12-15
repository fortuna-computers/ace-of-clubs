#include "net_util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

int net_set_blocking(int fd, bool blocking)
{
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0)
        return -1;
    return fcntl(fd, F_SETFL, blocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
}

uint32_t net_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

// Waits for the pending connect on fd: 0 connected, else an errno value.
static int connect_wait(int fd, int timeout_ms, int cancel_fd)
{
    struct pollfd p[2] = { { .fd = fd, .events = POLLOUT }, { .fd = cancel_fd, .events = POLLIN } };
    int r;
    do {
        r = poll(p, cancel_fd >= 0 ? 2 : 1, timeout_ms);
    } while (r < 0 && errno == EINTR);
    if (r == 0)
        return ETIMEDOUT;
    if (r < 0)
        return errno;
    if (cancel_fd >= 0 && (p[1].revents & POLLIN))
        return ECANCELED;
    int err = 0;
    socklen_t len = sizeof err;
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0)
        return errno;
    return err == ECONNRESET ? ECONNREFUSED : err;   // lwIP: a reset answering the SYN; Unix: refused
}

int net_connect_to(const struct addrinfo *ai, int timeout_ms, int cancel_fd)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
        return -1;
    net_set_blocking(fd, false);
    int err = 0;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        err = errno;
        if (err == EINPROGRESS)
            err = connect_wait(fd, timeout_ms, cancel_fd);
    }
    if (err != 0) {
        close(fd);
        errno = err;
        return -1;
    }
    net_set_blocking(fd, true);
    return fd;
}

int net_listen_tcp(int port, int backlog)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(fd, backlog) != 0
        || net_set_blocking(fd, false) != 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}

int net_accept(int listener, char ip[16], uint32_t *addr)
{
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    int fd = accept(listener, (struct sockaddr *)&peer, &len);
    if (fd < 0)
        return -1;
    strcpy(ip, "?");
    inet_ntop(AF_INET, &peer.sin_addr, ip, 16);
    *addr = ntohl(peer.sin_addr.s_addr);
    net_set_blocking(fd, false);
    return fd;
}
