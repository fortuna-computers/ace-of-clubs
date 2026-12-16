// poll() and select() for programs (task 6.4): wait until one of several
// fds is ready. Each look asks every file (file_poll); between looks the
// thread sleeps until a pipe, queue or terminal changes (file_poll_wake)
// or 100 ms pass (10 ms with a socket in the set: lwIP nudges no one), then
// asks proc_io_check, so Ctrl-C and kill reach it as they reach a blocked
// read. select() is poll() on the fds its sets name.
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdint.h>
#include <sys/select.h>
#include <sys/time.h>

#include "esp_log.h"
#include "file.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proc.h"
#include "proc_own.h"

static const char *TAG = "proc";

#define POLL_FDS_MAX   64                     // entries in one poll() call
#define WAIT_STEP      pdMS_TO_TICKS(100)     // between kill checks
#define FALLBACK_STEP  pdMS_TO_TICKS(10)      // when no poller slot is free
#define SOCKET_STEP    pdMS_TO_TICKS(10)      // with a socket in the set

// The ABI programs see (sdk/include/sys/poll.h, newlib's <sys/select.h>).
_Static_assert(POLLIN == 0x01 && POLLOUT == 0x08 && POLLERR == 0x20 && POLLHUP == 0x40
               && POLLNVAL == 0x80, "poll bits must match sdk/include/sys/poll.h");
_Static_assert(sizeof(struct pollfd) == 8, "struct pollfd must match the SDK's");
_Static_assert(FD_SETSIZE == 64, "fd_set must match the programs' (newlib's default)");

static int fail(int err)
{
    errno = -err;
    return -1;
}

// timeout ms (negative: no limit) in ticks, never shorter than asked: rounded
// up, plus one, since a wait that starts mid-tick ends up to a tick early.
static TickType_t timeout_ticks(int timeout)
{
    if (timeout < 0)
        return portMAX_DELAY;
    if (timeout == 0)
        return 0;
    uint64_t ticks = ((uint64_t)timeout * configTICK_RATE_HZ + 999) / 1000 + 1;
    return ticks >= portMAX_DELAY ? portMAX_DELAY - 1 : (TickType_t)ticks;
}

// One look at every entry: fills revents, and sets *socket when one is a
// socket. Returns how many are set, or -ESRCH for a kernel task.
static int look(struct pollfd *fds, nfds_t nfds, bool *socket)
{
    int ready = 0;
    for (nfds_t i = 0; i < nfds; i++) {
        fds[i].revents = 0;
        if (fds[i].fd < 0)
            continue;
        int err;
        PROC_USE use = { 0 };
        file_t *f = proc_file_at(fds[i].fd, "poll", &err, &use);
        if (err == -ESRCH)
            return err;
        fds[i].revents = f == NULL ? POLLNVAL : file_poll(f, fds[i].events);
        if (f != NULL && file_sock(f) >= 0)
            *socket = true;
        if (fds[i].revents != 0)
            ready++;
    }
    return ready;
}

// poll()'s work. Returns the count of ready entries (0: timeout) or -errno.
static int poll_files(struct pollfd *fds, nfds_t nfds, int timeout)
{
    if (nfds > POLL_FDS_MAX)
        return -EINVAL;
    if (nfds > 0 && fds == NULL)
        return -EFAULT;
    TickType_t left = timeout_ticks(timeout);
    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    static bool warned;
    for (;;) {
        // Registered before looking: a change after the look still ends
        // the wait (file.h).
        bool registered = file_poll_begin();
        if (!registered && !warned) {
            warned = true;
            ESP_LOGW(TAG, "poll: no free poller slot; waiting in %d ms steps",
                     (int)pdTICKS_TO_MS(FALLBACK_STEP));
        }
        bool socket = false;
        int ready = look(fds, nfds, &socket);
        if (ready != 0 || left == 0) {
            if (registered)
                file_poll_end();
            return ready;
        }
        TickType_t step = registered && !socket ? WAIT_STEP
                          : registered ? SOCKET_STEP : FALLBACK_STEP;
        if (left < step)
            step = left;
        if (registered) {
            file_poll_wait(step);
            file_poll_end();   // before the check, which may end the thread
        } else {
            vTaskDelay(step);
        }
        if (!proc_io_check())
            return -EINTR;
        if (xTaskCheckForTimeOut(&start, &left) == pdTRUE)
            left = 0;   // one last look, then 0
    }
}

int proc_poll(struct pollfd *fds, nfds_t nfds, int timeout)
{
    int n = poll_files(fds, nfds, timeout);
    return n >= 0 ? n : fail(n);
}

// select's timeval in poll's ms, rounded up; -1 for none, -2 if invalid.
static int timeval_ms(const struct timeval *tv)
{
    if (tv == NULL)
        return -1;
    if (tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000)
        return -2;
    int64_t ms = (int64_t)tv->tv_sec * 1000 + (tv->tv_usec + 999) / 1000;
    return ms > INT_MAX ? INT_MAX : (int)ms;
}

static bool in_set(const fd_set *set, int fd)
{
    return set != NULL && FD_ISSET(fd, set);
}

// POSIX's select: a closed fd in a set is EBADF; a hung-up pipe counts as
// readable, an error as readable and writable (a read or write would not
// wait: it fails or sees end of file). The sets are rewritten with what is
// ready; *timeout is left as it was.
int proc_select(int n, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
                struct timeval *timeout)
{
    if (n < 0 || n > FD_SETSIZE)
        return fail(-EINVAL);
    int ms = timeval_ms(timeout);
    if (ms == -2)
        return fail(-EINVAL);
    // Only fds below PROC_FILES_MAX can be open, so the array stays small
    // on the caller's stack (programs start with 8 KB).
    struct pollfd fds[PROC_FILES_MAX];
    nfds_t count = 0;
    for (int fd = 0; fd < n; fd++) {
        short events = (in_set(readfds, fd) ? POLLIN : 0)
                       | (in_set(writefds, fd) ? POLLOUT : 0)
                       | (in_set(exceptfds, fd) ? POLLPRI : 0);
        if (events == 0)
            continue;
        if (fd >= PROC_FILES_MAX)
            return fail(-EBADF);
        fds[count++] = (struct pollfd){ .fd = fd, .events = events };
    }
    int ready = poll_files(fds, count, ms);
    if (ready < 0)
        return fail(ready);
    for (nfds_t i = 0; i < count; i++) {
        if (fds[i].revents & POLLNVAL)
            return fail(-EBADF);
    }
    if (readfds != NULL)
        FD_ZERO(readfds);
    if (writefds != NULL)
        FD_ZERO(writefds);
    if (exceptfds != NULL)
        FD_ZERO(exceptfds);
    int bits = 0;
    for (nfds_t i = 0; i < count; i++) {
        short got = fds[i].revents;
        short asked = fds[i].events;
        if ((asked & POLLIN) && (got & (POLLIN | POLLHUP | POLLERR))) {
            FD_SET(fds[i].fd, readfds);
            bits++;
        }
        if ((asked & POLLOUT) && (got & (POLLOUT | POLLERR))) {
            FD_SET(fds[i].fd, writefds);
            bits++;
        }
        if ((asked & POLLPRI) && (got & POLLPRI)) {
            FD_SET(fds[i].fd, exceptfds);
            bits++;
        }
    }
    return bits;
}
