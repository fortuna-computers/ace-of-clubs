// poll(): wait until one of several fds is ready (Ace of Clubs, task 6.4).
// The toolchain has no <poll.h> for programs. The values and the struct
// match ESP-IDF's own <sys/poll.h>, which the kernel sees, so both sides
// agree whichever header a build finds first. POLLERR, POLLHUP and
// POLLNVAL are reported without being asked for.
#ifndef _ESP_PLATFORM_SYS_POLL_H_
#define _ESP_PLATFORM_SYS_POLL_H_

#define POLLIN      (1u << 0)   // a read would not wait
#define POLLRDNORM  (1u << 1)   // normal data to read (also given with POLLIN)
#define POLLRDBAND  (1u << 2)   // never reported
#define POLLPRI     (POLLRDBAND)
#define POLLOUT     (1u << 3)   // a write would not wait
#define POLLWRNORM  (POLLOUT)
#define POLLWRBAND  (1u << 4)   // never reported
#define POLLERR     (1u << 5)   // a pipe whose read end is closed
#define POLLHUP     (1u << 6)   // a pipe whose write end is closed
#define POLLNVAL    (1u << 7)   // fd is not open

#ifdef __cplusplus
extern "C" {
#endif

struct pollfd {
    int fd;          // negative: skipped, revents 0
    short events;    // what to wait for
    short revents;   // what is ready
};

typedef unsigned int nfds_t;

// Wait up to timeout ms (negative: no limit; 0: just look) until one of
// the nfds fds is ready. Returns how many have revents set, 0 on timeout,
// or -1 with errno (EINVAL: nfds over 64).
int poll(struct pollfd *fds, nfds_t nfds, int timeout);

#ifdef __cplusplus
}
#endif

#endif
