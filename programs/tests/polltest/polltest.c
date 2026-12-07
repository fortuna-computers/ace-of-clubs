// polltest: checks poll() and select() (task 6.4): readiness of pipes
// (data, room, either end closed), message queues (per access mode),
// files that never wait, bad and negative fds, timeouts, and wake-ups:
// a thread writing to a pipe or a queue ends another thread's poll at
// once, not at its next 100 ms step; two threads polling one pipe both
// wake. Prints one line per failed check and a summary.
// polltest wait: waits on stdin and the queue /polltest, prints which
// became ready ("stdin: LINE" or "queue: MESSAGE"), and exits.
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

#define PIPE_SIZE 4096   // kernel/file/file_pipe.c
#define PIPE_ATOMIC 512  // POSIX PIPE_BUF: POLLOUT needs this much room
#define Q "/polltest"

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// revents of one fd after poll(..., timeout).
static short poll_one(int fd, short events, int timeout)
{
    struct pollfd p = { .fd = fd, .events = events };
    int n = poll(&p, 1, timeout);
    if (n < 0)
        return -1;
    return p.revents;
}

static void test_pipe(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    CHECK(poll_one(p[0], POLLIN, 0) == 0);
    long start = now_ms();
    CHECK(poll_one(p[0], POLLIN, 50) == 0);
    long waited = now_ms() - start;
    CHECK(waited >= 50 && waited < 500);
    if (waited < 50 || waited >= 500)
        fprintf(stderr, "  waited %ld ms\n", waited);
    CHECK(poll_one(p[1], POLLOUT, 0) == POLLOUT);
    CHECK(poll_one(p[1], POLLIN, 0) == 0);   // the write end is never readable

    static char buf[PIPE_SIZE];   // static: the main stack is only 8 KB
    CHECK(write(p[1], "x", 1) == 1);
    CHECK(poll_one(p[0], POLLIN, 0) == POLLIN);
    CHECK(poll_one(p[0], POLLIN | POLLRDNORM, 0) == (POLLIN | POLLRDNORM));
    CHECK(read(p[0], buf, sizeof buf) == 1);

    // Less than PIPE_BUF of room: a write may wait, so no POLLOUT.
    memset(buf, 'a', sizeof buf);
    CHECK(write(p[1], buf, PIPE_SIZE - PIPE_ATOMIC) == PIPE_SIZE - PIPE_ATOMIC);
    CHECK(poll_one(p[1], POLLOUT, 0) == POLLOUT);
    CHECK(write(p[1], buf, 1) == 1);
    CHECK(poll_one(p[1], POLLOUT, 0) == 0);
    CHECK(read(p[0], buf, 100) == 100);
    CHECK(poll_one(p[1], POLLOUT, 0) == POLLOUT);

    // The write end closed: hang-up, reported without being asked for.
    CHECK(close(p[1]) == 0);
    CHECK(poll_one(p[0], POLLIN, 0) == (POLLIN | POLLHUP));
    CHECK(poll_one(p[0], 0, 0) == POLLHUP);
    while (read(p[0], buf, sizeof buf) > 0)
        ;
    CHECK(poll_one(p[0], POLLIN, -1) == POLLHUP);   // no wait: ready at once
    CHECK(close(p[0]) == 0);

    // The read end closed: a write would fail at once.
    CHECK(pipe(p) == 0);
    CHECK(close(p[0]) == 0);
    CHECK(poll_one(p[1], POLLOUT, 0) == (POLLOUT | POLLERR));
    CHECK(close(p[1]) == 0);
}

static void test_queue(void)
{
    mq_unlink(Q);
    struct mq_attr attr = { .mq_maxmsg = 2, .mq_msgsize = 16 };
    mqd_t rw = mq_open(Q, O_CREAT | O_RDWR, 0666, &attr);
    mqd_t ro = mq_open(Q, O_RDONLY);
    mqd_t wo = mq_open(Q, O_WRONLY);
    CHECK(rw >= 0 && ro >= 0 && wo >= 0);
    CHECK(poll_one(rw, POLLIN | POLLOUT, 0) == POLLOUT);
    CHECK(poll_one(ro, POLLIN | POLLOUT, 0) == 0);
    CHECK(poll_one(wo, POLLIN | POLLOUT, 0) == POLLOUT);
    CHECK(mq_send(wo, "one", 3, 0) == 0);
    CHECK(poll_one(rw, POLLIN | POLLOUT, 0) == (POLLIN | POLLOUT));
    CHECK(poll_one(ro, POLLIN | POLLOUT, 0) == POLLIN);
    CHECK(poll_one(wo, POLLIN | POLLOUT, 0) == POLLOUT);   // write-only: never POLLIN
    CHECK(mq_send(wo, "two", 3, 0) == 0);
    CHECK(poll_one(rw, POLLIN | POLLOUT, 0) == POLLIN);    // full
    CHECK(poll_one(wo, POLLOUT, 0) == 0);
    char buf[16];
    CHECK(mq_receive(ro, buf, sizeof buf, NULL) == 3);
    CHECK(poll_one(wo, POLLOUT, 0) == POLLOUT);
    mq_close(rw);
    mq_close(ro);
    mq_close(wo);
    mq_unlink(Q);
}

static void test_other_fds(void)
{
    int fd = open("/sys/tests/hello.txt", O_RDONLY);
    CHECK(fd >= 0);
    CHECK(poll_one(fd, POLLIN | POLLOUT, -1) == (POLLIN | POLLOUT));   // never waits
    CHECK(poll_one(fd, POLLPRI, 0) == 0);

    // A negative fd is skipped; a closed one is POLLNVAL and counts.
    CHECK(close(fd) == 0);
    struct pollfd p[3] = {
        { .fd = -1, .events = POLLIN, .revents = 123 },
        { .fd = fd, .events = POLLIN },
        { .fd = 1, .events = POLLOUT },
    };
    CHECK(poll(p, 3, 0) == 2);
    CHECK(p[0].revents == 0 && p[1].revents == POLLNVAL && p[2].revents == POLLOUT);
    CHECK(poll(NULL, 0, 20) == 0);   // only a sleep

    errno = 0;
    static struct pollfd many[65];
    CHECK(poll(many, 65, 0) == -1 && errno == EINVAL);
}

static void test_select(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    fd_set r, w;
    FD_ZERO(&r);
    FD_SET(p[0], &r);
    FD_ZERO(&w);
    FD_SET(p[1], &w);
    struct timeval tv = { .tv_sec = 0, .tv_usec = 0 };
    CHECK(select(p[1] + 1, &r, &w, NULL, &tv) == 1);
    CHECK(!FD_ISSET(p[0], &r) && FD_ISSET(p[1], &w));

    FD_ZERO(&r);
    FD_SET(p[0], &r);
    tv = (struct timeval){ .tv_sec = 0, .tv_usec = 50000 };
    long start = now_ms();
    CHECK(select(p[0] + 1, &r, NULL, NULL, &tv) == 0);
    CHECK(now_ms() - start >= 50);
    CHECK(!FD_ISSET(p[0], &r));

    CHECK(write(p[1], "x", 1) == 1);
    FD_SET(p[0], &r);
    CHECK(select(p[0] + 1, &r, NULL, NULL, NULL) == 1 && FD_ISSET(p[0], &r));

    // A hung-up pipe counts as readable (a read sees end of file).
    char c;
    CHECK(read(p[0], &c, 1) == 1);
    CHECK(close(p[1]) == 0);
    FD_ZERO(&r);
    FD_SET(p[0], &r);
    CHECK(select(p[0] + 1, &r, NULL, NULL, NULL) == 1 && FD_ISSET(p[0], &r));

    FD_ZERO(&r);
    FD_SET(p[1], &r);   // closed
    errno = 0;
    CHECK(select(p[1] + 1, &r, NULL, NULL, &tv) == -1 && errno == EBADF);
    FD_ZERO(&r);
    FD_SET(40, &r);   // past the fd table: never open
    errno = 0;
    CHECK(select(41, &r, NULL, NULL, &tv) == -1 && errno == EBADF);
    errno = 0;
    CHECK(select(FD_SETSIZE + 1, NULL, NULL, NULL, &tv) == -1 && errno == EINVAL);
    tv.tv_usec = 1000000;
    errno = 0;
    CHECK(select(0, NULL, NULL, NULL, &tv) == -1 && errno == EINVAL);
    CHECK(close(p[0]) == 0);
}

// A writer that waits, then writes one byte to fd (a pipe or a queue).
struct writer {
    int fd;
    bool queue;
    int delay_ms;
};

static void *write_later(void *arg)
{
    struct writer *w = arg;
    usleep(w->delay_ms * 1000);
    if (w->queue)
        mq_send(w->fd, "w", 1, 0);
    else
        write(w->fd, "w", 1);
    return NULL;
}

// A poll with no timeout ends within 70 ms of the write 30 ms in: a nudge,
// not the 100 ms step (which would end it at about 100 ms).
static void check_wakes(int read_fd, int write_fd, bool queue)
{
    struct writer w = { .fd = write_fd, .queue = queue, .delay_ms = 30 };
    pthread_t t;
    CHECK(pthread_create(&t, NULL, write_later, &w) == 0);
    long start = now_ms();
    CHECK(poll_one(read_fd, POLLIN, -1) == POLLIN);
    long waited = now_ms() - start;
    CHECK(waited >= 20 && waited < 70);
    if (waited >= 70)
        fprintf(stderr, "  woke after %ld ms\n", waited);
    pthread_join(t, NULL);
}

static void *poll_pipe(void *arg)
{
    int fd = *(int *)arg;
    return (void *)(long)poll_one(fd, POLLIN, 2000);
}

static void test_wakeups(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    check_wakes(p[0], p[1], false);

    // Two threads waiting on one pipe both see it ready.
    char c;
    CHECK(read(p[0], &c, 1) == 1);
    pthread_t a, b;
    CHECK(pthread_create(&a, NULL, poll_pipe, &p[0]) == 0);
    CHECK(pthread_create(&b, NULL, poll_pipe, &p[0]) == 0);
    usleep(30000);
    CHECK(write(p[1], "x", 1) == 1);
    void *ra, *rb;
    pthread_join(a, &ra);
    pthread_join(b, &rb);
    CHECK((long)ra == POLLIN && (long)rb == POLLIN);
    close(p[0]);
    close(p[1]);

    mq_unlink(Q);
    mqd_t q = mq_open(Q, O_CREAT | O_RDWR, 0666, NULL);
    CHECK(q >= 0);
    check_wakes(q, q, true);
    mq_close(q);
    mq_unlink(Q);
}

// polltest wait: whichever of stdin and the queue Q comes first.
static int wait_mode(void)
{
    mqd_t q = mq_open(Q, O_CREAT | O_RDONLY, 0666, NULL);
    if (q < 0) {
        perror(Q);
        return 1;
    }
    struct pollfd p[2] = { { .fd = 0, .events = POLLIN }, { .fd = q, .events = POLLIN } };
    printf("waiting\n");
    fflush(stdout);
    if (poll(p, 2, -1) < 0) {
        perror("poll");
        return 1;
    }
    char buf[1024];
    if (p[0].revents & POLLIN) {
        ssize_t n = read(0, buf, sizeof buf - 1);
        buf[n > 0 ? n : 0] = '\0';
        printf("stdin: %s", buf);
    }
    if (p[1].revents & POLLIN) {
        ssize_t n = mq_receive(q, buf, sizeof buf, NULL);
        printf("queue: %.*s\n", n > 0 ? (int)n : 0, buf);
    }
    mq_close(q);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "wait") == 0)
        return wait_mode();
    test_pipe();
    test_queue();
    test_other_fds();
    test_select();
    test_wakeups();
    printf("polltest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
