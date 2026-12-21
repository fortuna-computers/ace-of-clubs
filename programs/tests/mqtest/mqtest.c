// mqtest: checks POSIX message queues (task 6.3): mq_open's rules, limits,
// sends and receives, O_NONBLOCK, timeouts, unlink, the /mq directory, a
// queue freed with its last fd (also when its holder crashes), a child
// talking by name or through its stdin, and a thread woken by a send.
// Prints one line per failed check and a summary.
// mqtest child NAME: receives "ping" on NAME, answers "pong" on NAME-reply.
// mqtest stdin: reads one message from fd 0 (a queue) and exits with its length.
// mqtest crash NAME: creates NAME and faults while holding it.
// mqtest hold NAME MS: sends "r" on NAME, holds it MS milliseconds, exits.
// mqtest fill: opens queues until ENOSPC (exit 0), through children when
// its fds run out.
#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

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

#define Q "/mqtest"

static bool in_mq_dir(const char *name)
{
    char path[64];
    snprintf(path, sizeof path, "/mq%s", name);
    struct stat st;
    return stat(path, &st) == 0 && S_ISFIFO(st.st_mode);
}

static void test_open_rules(void)
{
    mq_unlink(Q);
    errno = 0;
    CHECK(mq_open(Q, O_RDWR) == -1 && errno == ENOENT);
    mqd_t q = mq_open(Q, O_CREAT | O_EXCL | O_RDWR, 0666, NULL);
    CHECK(q >= 3);
    errno = 0;
    CHECK(mq_open(Q, O_CREAT | O_EXCL | O_RDWR, 0666, NULL) == -1 && errno == EEXIST);
    mqd_t q2 = mq_open(Q, O_CREAT | O_WRONLY, 0666, NULL);   // the same queue
    CHECK(q2 >= 3 && q2 != q);

    struct mq_attr a;
    CHECK(mq_getattr(q, &a) == 0);
    CHECK(a.mq_maxmsg == 10 && a.mq_msgsize == 1024 && a.mq_curmsgs == 0 && a.mq_flags == 0);
    CHECK(mq_send(q2, "hi", 2, 0) == 0);
    CHECK(mq_getattr(q, &a) == 0 && a.mq_curmsgs == 1);

    errno = 0;
    CHECK(mq_open("noslash", O_RDWR | O_CREAT, 0666, NULL) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(mq_open("/a/b", O_RDWR | O_CREAT, 0666, NULL) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(mq_open("/0123456789012345678901234567890123", O_RDWR | O_CREAT, 0666, NULL) == -1
          && errno == ENAMETOOLONG);
    struct mq_attr big = { .mq_maxmsg = 65, .mq_msgsize = 16 };
    errno = 0;
    CHECK(mq_open("/mqtest-big", O_RDWR | O_CREAT, 0666, &big) == -1 && errno == EINVAL);
    big = (struct mq_attr){ .mq_maxmsg = 4, .mq_msgsize = 8193 };
    errno = 0;
    CHECK(mq_open("/mqtest-big", O_RDWR | O_CREAT, 0666, &big) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(mq_close(999) == -1 && errno == EBADF);
    errno = 0;
    CHECK(mq_send(1, "x", 1, 0) == -1 && errno == EBADF);   // a terminal, not a queue

    CHECK(mq_close(q2) == 0);
    CHECK(mq_close(q) == 0);
    // The last close freed it, message and all.
    errno = 0;
    CHECK(mq_open(Q, O_RDWR) == -1 && errno == ENOENT);
}

static void test_send_receive(void)
{
    struct mq_attr attr = { .mq_maxmsg = 2, .mq_msgsize = 16 };
    mqd_t q = mq_open(Q, O_CREAT | O_RDWR | O_NONBLOCK, 0666, &attr);
    CHECK(q >= 0);
    char buf[16];
    unsigned prio = 99;
    errno = 0;
    CHECK(mq_receive(q, buf, sizeof buf, &prio) == -1 && errno == EAGAIN);
    CHECK(mq_send(q, "one", 3, 0) == 0);
    CHECK(mq_send(q, "", 0, 0) == 0);
    errno = 0;
    CHECK(mq_send(q, "three", 5, 0) == -1 && errno == EAGAIN);
    errno = 0;
    CHECK(mq_receive(q, buf, 15, &prio) == -1 && errno == EMSGSIZE);
    CHECK(mq_receive(q, buf, sizeof buf, &prio) == 3 && memcmp(buf, "one", 3) == 0 && prio == 0);
    CHECK(mq_receive(q, buf, sizeof buf, NULL) == 0);
    errno = 0;
    CHECK(mq_send(q, "seventeen bytes!!", 17, 0) == -1 && errno == EMSGSIZE);
    errno = 0;
    CHECK(mq_send(q, "x", 1, 1) == -1 && errno == EINVAL);   // priority 0 only
    errno = 0;
    CHECK(mq_notify(q, NULL) == -1 && errno == ENOSYS);

    // read() and write() are one message each.
    CHECK(write(q, "via write", 9) == 9);
    CHECK(read(q, buf, sizeof buf) == 9 && memcmp(buf, "via write", 9) == 0);
    errno = 0;
    CHECK(lseek(q, 0, SEEK_SET) == -1 && errno == ESPIPE);

    // mq_setattr changes O_NONBLOCK only.
    struct mq_attr old, now = { .mq_flags = 0, .mq_maxmsg = 50 };
    CHECK(mq_setattr(q, &now, &old) == 0 && old.mq_flags == O_NONBLOCK);
    CHECK(mq_getattr(q, &now) == 0 && now.mq_flags == 0 && now.mq_maxmsg == 2);

    // A blocking receive with a deadline gives up with ETIMEDOUT.
    // The deadline is on CLOCK_REALTIME (POSIX), but the elapsed time is read
    // on CLOCK_MONOTONIC: NTP or a clock set can step the realtime clock
    // during the wait and would put the measure outside the window.
    struct timespec t0, m0, m1, until;
    clock_gettime(CLOCK_MONOTONIC, &m0);
    clock_gettime(CLOCK_REALTIME, &t0);
    until = t0;
    until.tv_nsec += 300 * 1000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    errno = 0;
    CHECK(mq_timedreceive(q, buf, sizeof buf, NULL, &until) == -1 && errno == ETIMEDOUT);
    clock_gettime(CLOCK_MONOTONIC, &m1);
    long ms = (m1.tv_sec - m0.tv_sec) * 1000 + (m1.tv_nsec - m0.tv_nsec) / 1000000;
    CHECK(ms >= 250 && ms < 1000);
    // A deadline in the past still succeeds when it need not wait.
    CHECK(mq_timedsend(q, "late", 4, 0, &t0) == 0);
    CHECK(mq_timedreceive(q, buf, sizeof buf, NULL, &t0) == 4);
    until.tv_nsec = 1000000000L;
    errno = 0;
    CHECK(mq_timedreceive(q, buf, sizeof buf, NULL, &until) == -1 && errno == EINVAL);
    CHECK(mq_close(q) == 0);
}

static void test_access_mode(void)
{
    mqd_t w = mq_open(Q, O_CREAT | O_WRONLY, 0666, NULL);
    mqd_t r = mq_open(Q, O_RDONLY);
    char buf[1024];
    errno = 0;
    CHECK(mq_receive(w, buf, sizeof buf, NULL) == -1 && errno == EBADF);
    errno = 0;
    CHECK(mq_send(r, "x", 1, 0) == -1 && errno == EBADF);
    CHECK(mq_send(w, "x", 1, 0) == 0);
    CHECK(mq_receive(r, buf, sizeof buf, NULL) == 1);
    mq_close(w);
    mq_close(r);
}

static void test_unlink_and_dir(void)
{
    mqd_t q = mq_open(Q, O_CREAT | O_RDWR, 0666, NULL);
    CHECK(in_mq_dir(Q));
    struct stat st;
    CHECK(mq_send(q, "a", 1, 0) == 0 && mq_send(q, "b", 1, 0) == 0);
    CHECK(stat("/mq" Q, &st) == 0 && st.st_size == 2);   // messages waiting
    CHECK(fstat(q, &st) == 0 && S_ISFIFO(st.st_mode) && st.st_size == 2);
    errno = 0;
    CHECK(open("/mq" Q, O_RDONLY) == -1 && errno == EACCES);
    errno = 0;
    CHECK(open("/mq/new", O_WRONLY | O_CREAT, 0666) == -1 && errno == EACCES);
    CHECK(stat("/mq", &st) == 0 && S_ISDIR(st.st_mode));

    // Unlinked: the name is gone, the queue still works for its holders,
    // and the name can be made again as a new queue.
    CHECK(mq_unlink(Q) == 0);
    CHECK(!in_mq_dir(Q));
    errno = 0;
    CHECK(mq_unlink(Q) == -1 && errno == ENOENT);
    char buf[1024];
    CHECK(mq_receive(q, buf, sizeof buf, NULL) == 1 && buf[0] == 'a');
    mqd_t fresh = mq_open(Q, O_CREAT | O_EXCL | O_RDWR, 0666, NULL);
    CHECK(fresh >= 0);
    struct mq_attr a;
    CHECK(mq_getattr(fresh, &a) == 0 && a.mq_curmsgs == 0);
    CHECK(mq_getattr(q, &a) == 0 && a.mq_curmsgs == 1);
    mq_close(q);
    // unlink() on /mq is mq_unlink().
    CHECK(unlink("/mq" Q) == 0 && !in_mq_dir(Q));
    mq_close(fresh);
}

static int spawn(char *const argv[], const posix_spawn_file_actions_t *actions)
{
    pid_t pid;
    int err = posix_spawn(&pid, "/sd/tests/mqtest", actions, NULL, argv, environ);
    return err == 0 ? pid : -1;
}

static int wait_code(int pid)
{
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// 32 queues in the system, and a process has 32 fds (29 free): each process
// in a chain opens queues until its fds run out, then starts the next,
// until one sees the system's limit (ENOSPC). Exit codes carry the result.
static void test_queue_limit(void)
{
    char *argv[] = { "mqtest", "fill", NULL };
    int pid = spawn(argv, NULL);
    CHECK(pid > 0);
    CHECK(wait_code(pid) == 0);
    // All closed with their processes, never unlinked: freed, so the
    // table has room again.
    mqd_t q = mq_open("/mqtest-after", O_CREAT | O_RDWR, 0666, NULL);
    CHECK(q >= 0);
    mq_close(q);
}

static int child_fill(void)
{
    struct mq_attr small = { .mq_maxmsg = 1, .mq_msgsize = 1 };
    for (int i = 0;; i++) {
        char name[24];
        snprintf(name, sizeof name, "/mqf%d-%d", getpid(), i);
        if (mq_open(name, O_CREAT | O_EXCL | O_RDWR, 0666, &small) >= 0)
            continue;
        if (errno == ENOSPC)
            return 0;
        if (errno != EMFILE || i == 0)
            return 10;
        char *argv[] = { "mqtest", "fill", NULL };
        int pid = spawn(argv, NULL);
        return pid > 0 ? wait_code(pid) : 11;
    }
}

static void test_child_by_name(void)
{
    mqd_t req = mq_open("/mqtest-req", O_CREAT | O_WRONLY, 0666, NULL);
    mqd_t rep = mq_open("/mqtest-req-reply", O_CREAT | O_RDONLY, 0666, NULL);
    char *argv[] = { "mqtest", "child", "/mqtest-req", NULL };
    int pid = spawn(argv, NULL);
    CHECK(pid > 0);
    CHECK(mq_send(req, "ping", 4, 0) == 0);
    char buf[1024];
    CHECK(mq_receive(rep, buf, sizeof buf, NULL) == 4 && memcmp(buf, "pong", 4) == 0);
    CHECK(wait_code(pid) == 0);
    mq_unlink("/mqtest-req");
    mq_unlink("/mqtest-req-reply");
    mq_close(req);
    mq_close(rep);
}

static int child(const char *name)
{
    char reply_name[40];
    snprintf(reply_name, sizeof reply_name, "%s-reply", name);
    mqd_t req = mq_open(name, O_RDONLY);
    mqd_t rep = mq_open(reply_name, O_WRONLY);
    char buf[1024];
    if (req < 0 || rep < 0 || mq_receive(req, buf, sizeof buf, NULL) != 4
        || memcmp(buf, "ping", 4) != 0)
        return 1;
    return mq_send(rep, "pong", 4, 0) == 0 ? 0 : 2;
}

static void test_child_stdin(void)
{
    // An anonymous queue: unlinked at once, handed over as fd 0.
    mqd_t q = mq_open("/mqtest-stdin", O_CREAT | O_RDWR, 0666, NULL);
    mq_unlink("/mqtest-stdin");
    CHECK(mq_send(q, "twelve bytes", 12, 0) == 0);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, q, 0);
    char *argv[] = { "mqtest", "stdin", NULL };
    int pid = spawn(argv, &fa);
    posix_spawn_file_actions_destroy(&fa);
    CHECK(pid > 0);
    CHECK(wait_code(pid) == 12);
    mq_close(q);
}

static int child_stdin(void)
{
    char buf[1024];
    ssize_t n = read(0, buf, sizeof buf);
    return n < 0 ? 255 : (int)n;
}

static void test_crash_frees(void)
{
    char *argv[] = { "mqtest", "crash", "/mqtest-crash", NULL };
    int pid = spawn(argv, NULL);
    CHECK(pid > 0);
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == 139);
    CHECK(!in_mq_dir("/mqtest-crash"));
}

static int child_crash(const char *name)
{
    if (mq_open(name, O_CREAT | O_RDWR, 0666, NULL) < 0)
        return 1;
    volatile int *bad = NULL;
    *bad = 1;
    return 2;
}

static void *late_sender(void *arg)
{
    usleep(200 * 1000);
    mq_send(*(mqd_t *)arg, "wake", 4, 0);
    return NULL;
}

static void test_thread_wakes_receiver(void)
{
    mqd_t q = mq_open("/mqtest-thr", O_CREAT | O_RDWR, 0666, NULL);
    mq_unlink("/mqtest-thr");
    pthread_t t;
    CHECK(pthread_create(&t, NULL, late_sender, &q) == 0);
    char buf[1024];
    CHECK(mq_receive(q, buf, sizeof buf, NULL) == 4 && memcmp(buf, "wake", 4) == 0);
    CHECK(pthread_join(t, NULL) == 0);
    mq_close(q);
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

// What poll says about q's POLLHUP, waiting up to ms; *took: how long.
static bool hup_within(mqd_t q, int ms, long *took)
{
    struct pollfd p = { .fd = q, .events = POLLIN };
    long start = now_ms();
    int n = poll(&p, 1, ms);
    *took = now_ms() - start;
    return n == 1 && (p.revents & POLLHUP);
}

// POLLHUP: the caller holds the queue alone and it has no name.
static void test_pollhup(void)
{
    long took;
    mqd_t q = mq_open("/mqtest-hup", O_CREAT | O_EXCL | O_RDONLY, 0666, NULL);
    CHECK(q >= 0);
    CHECK(!hup_within(q, 0, &took));   // alone, but named: a server's queue

    // The other side closes by exiting: a poll already waiting is woken.
    char *argv[] = { "mqtest", "hold", "/mqtest-hup", "300", NULL };
    int pid = spawn(argv, NULL);
    CHECK(pid > 0);
    char buf[1024];
    CHECK(mq_receive(q, buf, sizeof buf, NULL) == 1);
    CHECK(mq_unlink("/mqtest-hup") == 0);
    CHECK(!hup_within(q, 0, &took));   // nameless, but two holders
    CHECK(hup_within(q, 2000, &took) && took < 300 + 100);
    CHECK(wait_code(pid) == 0);
    mq_close(q);

    // The other side is killed: POLLHUP within 100 ms.
    q = mq_open("/mqtest-hup", O_CREAT | O_EXCL | O_RDONLY, 0666, NULL);
    char *argv2[] = { "mqtest", "hold", "/mqtest-hup", "10000", NULL };
    pid = spawn(argv2, NULL);
    CHECK(pid > 0);
    CHECK(mq_receive(q, buf, sizeof buf, NULL) == 1);
    CHECK(mq_unlink("/mqtest-hup") == 0);
    CHECK(kill(pid, SIGTERM) == 0);
    CHECK(hup_within(q, 2000, &took) && took < 100);
    int status;
    CHECK(waitpid(pid, &status, 0) == pid);
    mq_close(q);

    // Unlinking the name of a queue held alone hangs it up too.
    q = mq_open("/mqtest-hup", O_CREAT | O_EXCL | O_RDWR, 0666, NULL);
    CHECK(!hup_within(q, 0, &took));
    CHECK(mq_unlink("/mqtest-hup") == 0);
    CHECK(hup_within(q, 0, &took));
    mq_close(q);
}

static int child_hold(const char *name, int ms)
{
    mqd_t q = mq_open(name, O_WRONLY);
    if (q < 0 || mq_send(q, "r", 1, 0) != 0)
        return 1;
    usleep((useconds_t)ms * 1000);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "hold") == 0)
        return child_hold(argv[2], atoi(argv[3]));
    if (argc == 3 && strcmp(argv[1], "child") == 0)
        return child(argv[2]);
    if (argc == 2 && strcmp(argv[1], "stdin") == 0)
        return child_stdin();
    if (argc == 3 && strcmp(argv[1], "crash") == 0)
        return child_crash(argv[2]);
    if (argc == 2 && strcmp(argv[1], "fill") == 0)
        return child_fill();

    test_open_rules();
    test_send_receive();
    test_access_mode();
    test_unlink_and_dir();
    test_queue_limit();
    test_child_by_name();
    test_child_stdin();
    test_crash_frees();
    test_thread_wakes_receiver();
    test_pollhup();
    printf("mqtest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
