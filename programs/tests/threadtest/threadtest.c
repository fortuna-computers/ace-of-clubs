// threadtest: checks threads (task 6.2): pthreads and C11 <threads.h>.
// With no argument it runs the checks, prints one line per failed one and
// a summary. The other modes are for test/board/threads.t, which checks
// what only the shell sees (exit codes, timing, kill):
//   threadtest exit       a worker calls exit(7) while main waits in join
//   threadtest mainexit   main calls thrd_exit; a worker ends the process later (0)
//   threadtest spin       main returns 3 while a worker spins (stopped by force)
//   threadtest fault      a worker writes through NULL (139)
//   threadtest busy N     N workers spin and main sleeps: for kill, Ctrl-C and ps
//   threadtest fill N S   N workers with 16 KB stacks sleep S seconds; exit 0 if all
//                         started (a few of these at once fill internal RAM: 16.52)
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>
#include <unistd.h>

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);         \
        }                                                                   \
    } while (0)

static void sleep_ms(long ms)
{
    usleep((useconds_t)ms * 1000);
}

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// An absolute CLOCK_REALTIME time ms from now, for the timed waits.
static struct timespec in_ms(long ms)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (ms % 1000) * 1000000;
    if (ts.tv_nsec >= 1000000000) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000;
    }
    return ts;
}

// --- create, join, exit values

static void *return_arg_plus_one(void *arg)
{
    return (void *)((intptr_t)arg + 1);
}

static void *exit_with_self(void *arg)
{
    (void)arg;
    pthread_exit((void *)(uintptr_t)pthread_self());
}

static void test_create_join(void)
{
    pthread_t t;
    void *result = NULL;
    CHECK(pthread_create(&t, NULL, return_arg_plus_one, (void *)41) == 0);
    CHECK(pthread_join(t, &result) == 0);
    CHECK((intptr_t)result == 42);
    CHECK(pthread_join(t, NULL) == ESRCH);   // joined already: gone

    CHECK(pthread_create(&t, NULL, exit_with_self, NULL) == 0);
    CHECK(pthread_join(t, &result) == 0);
    CHECK((pthread_t)(uintptr_t)result == t);   // its pthread_self was t
    CHECK(!pthread_equal(t, pthread_self()));
    CHECK(pthread_equal(pthread_self(), pthread_self()));

    CHECK(pthread_join(pthread_self(), NULL) == EDEADLK);
    CHECK(pthread_join(999999, NULL) == ESRCH);
    CHECK(pthread_detach(999999) == ESRCH);
}

// --- detach

static volatile int detached_ran;

static void *set_flag(void *arg)
{
    (void)arg;
    detached_ran = 1;
    return NULL;
}

static void test_detach(void)
{
    pthread_attr_t attr;
    int state = -1;
    CHECK(pthread_attr_init(&attr) == 0);
    CHECK(pthread_attr_getdetachstate(&attr, &state) == 0 && state == PTHREAD_CREATE_JOINABLE);
    CHECK(pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED) == 0);
    CHECK(pthread_attr_setdetachstate(&attr, 99) == EINVAL);
    pthread_t t;
    CHECK(pthread_create(&t, &attr, set_flag, NULL) == 0);
    CHECK(pthread_attr_destroy(&attr) == 0);
    CHECK(pthread_join(t, NULL) == EINVAL || pthread_join(t, NULL) == ESRCH);
    for (int i = 0; i < 100 && !detached_ran; i++)
        sleep_ms(10);
    CHECK(detached_ran);

    // Detached after it started, then after it ended.
    detached_ran = 0;
    CHECK(pthread_create(&t, NULL, set_flag, NULL) == 0);
    sleep_ms(50);
    CHECK(detached_ran);
    CHECK(pthread_detach(t) == 0);
    CHECK(pthread_detach(t) == ESRCH);   // ended and detached: freed
}

// --- limits: 8 threads per process, main's included

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;

static void *wait_at_gate(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&gate);
    pthread_mutex_unlock(&gate);
    return NULL;
}

static void test_limit(void)
{
    pthread_t t[8];
    CHECK(pthread_mutex_lock(&gate) == 0);
    int made = 0;
    while (made < 8 && pthread_create(&t[made], NULL, wait_at_gate, NULL) == 0)
        made++;
    CHECK(made == 7);
    pthread_t extra;
    CHECK(pthread_create(&extra, NULL, wait_at_gate, NULL) == EAGAIN);
    thrd_t c11;
    CHECK(thrd_create(&c11, (thrd_start_t)(void *)0x1, NULL) == thrd_nomem);
    CHECK(pthread_mutex_unlock(&gate) == 0);
    for (int i = 0; i < made; i++)
        CHECK(pthread_join(t[i], NULL) == 0);
    // Joined threads free their places.
    CHECK(pthread_create(&extra, NULL, wait_at_gate, NULL) == 0);
    CHECK(pthread_join(extra, NULL) == 0);
}

// --- a mutex shared by threads on both cores

#define ADDERS 6
#define ADDS   20000

static pthread_mutex_t counter_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile long counter;

static void *add_many(void *arg)
{
    (void)arg;
    for (int i = 0; i < ADDS; i++) {
        pthread_mutex_lock(&counter_lock);
        long v = counter;
        if (i % 1000 == 0)
            sched_yield();   // let the others try while it holds the lock
        counter = v + 1;
        pthread_mutex_unlock(&counter_lock);
    }
    return NULL;
}

static void test_mutex_counter(void)
{
    pthread_t t[ADDERS];
    counter = 0;
    for (int i = 0; i < ADDERS; i++)
        CHECK(pthread_create(&t[i], NULL, add_many, NULL) == 0);
    for (int i = 0; i < ADDERS; i++)
        CHECK(pthread_join(t[i], NULL) == 0);
    CHECK(counter == (long)ADDERS * ADDS);
}

// --- mutex kinds and errors

static pthread_mutex_t held;
static int other_result;

static void *try_held(void *arg)
{
    (void)arg;
    other_result = pthread_mutex_trylock(&held);
    return NULL;
}

static void *unlock_held(void *arg)
{
    (void)arg;
    other_result = pthread_mutex_unlock(&held);
    return NULL;
}

static void *timedlock_held(void *arg)
{
    (void)arg;
    struct timespec until = in_ms(150);
    other_result = pthread_mutex_timedlock(&held, &until);
    if (other_result == 0)
        pthread_mutex_unlock(&held);
    return NULL;
}

static void run_and_join(void *(*f)(void *))
{
    pthread_t t;
    CHECK(pthread_create(&t, NULL, f, NULL) == 0);
    CHECK(pthread_join(t, NULL) == 0);
}

static void test_mutex_kinds(void)
{
    pthread_mutexattr_t attr;
    int type = -1;
    CHECK(pthread_mutexattr_init(&attr) == 0);
    CHECK(pthread_mutexattr_gettype(&attr, &type) == 0 && type == PTHREAD_MUTEX_NORMAL);
    CHECK(pthread_mutexattr_settype(&attr, 42) == EINVAL);

    CHECK(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) == 0);
    pthread_mutex_t rec;
    CHECK(pthread_mutex_init(&rec, &attr) == 0);
    CHECK(pthread_mutex_lock(&rec) == 0);
    CHECK(pthread_mutex_lock(&rec) == 0);
    CHECK(pthread_mutex_trylock(&rec) == 0);
    CHECK(pthread_mutex_unlock(&rec) == 0);
    CHECK(pthread_mutex_unlock(&rec) == 0);
    CHECK(pthread_mutex_destroy(&rec) == EBUSY);   // still held once
    CHECK(pthread_mutex_unlock(&rec) == 0);
    CHECK(pthread_mutex_unlock(&rec) == EPERM);    // not held
    CHECK(pthread_mutex_destroy(&rec) == 0);
    CHECK(pthread_mutex_lock(&rec) == EINVAL);     // destroyed

    CHECK(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK) == 0);
    pthread_mutex_t check;
    CHECK(pthread_mutex_init(&check, &attr) == 0);
    CHECK(pthread_mutex_lock(&check) == 0);
    CHECK(pthread_mutex_lock(&check) == EDEADLK);
    CHECK(pthread_mutex_unlock(&check) == 0);
    CHECK(pthread_mutex_destroy(&check) == 0);
    CHECK(pthread_mutexattr_destroy(&attr) == 0);

    // Another thread: trylock fails, unlock is refused, timedlock times out.
    CHECK(pthread_mutex_init(&held, NULL) == 0);
    CHECK(pthread_mutex_lock(&held) == 0);
    run_and_join(try_held);
    CHECK(other_result == EBUSY);
    run_and_join(unlock_held);
    CHECK(other_result == EPERM);
    long start = now_ms();
    run_and_join(timedlock_held);
    long took = now_ms() - start;
    CHECK(other_result == ETIMEDOUT);
    CHECK(took >= 100 && took < 1000);
    CHECK(pthread_mutex_unlock(&held) == 0);
    run_and_join(timedlock_held);
    CHECK(other_result == 0);   // free now: it took it
    CHECK(pthread_mutex_destroy(&held) == 0);

    pthread_mutex_t bad = 0x12345678;
    CHECK(pthread_mutex_lock(&bad) == EINVAL);
    struct timespec wrong = { .tv_sec = 0, .tv_nsec = 2000000000 };
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    CHECK(pthread_mutex_timedlock(&m, &wrong) == EINVAL);
    CHECK(pthread_mutex_destroy(&m) == 0);
}

// --- condition variables

#define ROUNDS 500

static pthread_mutex_t pp_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pp_cond = PTHREAD_COND_INITIALIZER;
static int turn;   // 0: main's, 1: the other's

static void *pong(void *arg)
{
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        pthread_mutex_lock(&pp_lock);
        while (turn != 1)
            pthread_cond_wait(&pp_cond, &pp_lock);
        turn = 0;
        pthread_cond_signal(&pp_cond);
        pthread_mutex_unlock(&pp_lock);
    }
    return NULL;
}

static pthread_cond_t go = PTHREAD_COND_INITIALIZER;
static int started, released;

static void *wait_for_go(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&pp_lock);
    started++;
    while (!released)
        pthread_cond_wait(&go, &pp_lock);
    started--;
    pthread_mutex_unlock(&pp_lock);
    return NULL;
}

static void test_cond(void)
{
    pthread_t t;
    CHECK(pthread_create(&t, NULL, pong, NULL) == 0);
    int rounds = 0;
    for (int i = 0; i < ROUNDS; i++) {
        pthread_mutex_lock(&pp_lock);
        turn = 1;
        pthread_cond_signal(&pp_cond);
        while (turn != 0)
            pthread_cond_wait(&pp_cond, &pp_lock);
        rounds++;
        pthread_mutex_unlock(&pp_lock);
    }
    CHECK(pthread_join(t, NULL) == 0);
    CHECK(rounds == ROUNDS);

    // Broadcast wakes every waiter.
    pthread_t w[4];
    for (int i = 0; i < 4; i++)
        CHECK(pthread_create(&w[i], NULL, wait_for_go, NULL) == 0);
    for (int i = 0; i < 100; i++) {
        pthread_mutex_lock(&pp_lock);
        int n = started;
        pthread_mutex_unlock(&pp_lock);
        if (n == 4)
            break;
        sleep_ms(10);
    }
    pthread_mutex_lock(&pp_lock);
    CHECK(started == 4);
    released = 1;
    CHECK(pthread_cond_broadcast(&go) == 0);
    pthread_mutex_unlock(&pp_lock);
    for (int i = 0; i < 4; i++)
        CHECK(pthread_join(w[i], NULL) == 0);
    CHECK(started == 0);

    // A timed wait with no signal times out, holding the mutex again.
    pthread_mutex_lock(&pp_lock);
    struct timespec until = in_ms(150);
    long start = now_ms();
    CHECK(pthread_cond_timedwait(&go, &pp_lock, &until) == ETIMEDOUT);
    long took = now_ms() - start;
    CHECK(took >= 100 && took < 1000);
    CHECK(pthread_mutex_trylock(&pp_lock) == EBUSY);   // held again, by this thread
    pthread_mutex_unlock(&pp_lock);
    CHECK(pthread_cond_wait(&go, &pp_lock) == EPERM);   // mutex not held
    CHECK(pthread_cond_destroy(&go) == 0);
    pthread_cond_t c;
    CHECK(pthread_cond_init(&c, NULL) == 0);
    CHECK(pthread_cond_signal(&c) == 0);   // no waiters: nothing happens
    CHECK(pthread_cond_destroy(&c) == 0);
}

// --- pthread_once and keys

static pthread_once_t once = PTHREAD_ONCE_INIT;
static int once_runs;

static void init_once(void)
{
    once_runs++;
    sleep_ms(50);   // the others wait meanwhile
}

static void *call_init_once(void *arg)
{
    (void)arg;
    pthread_once(&once, init_once);
    return (void *)(intptr_t)once_runs;
}

static pthread_key_t key;
static int destructed;   // sum of the values the destructor saw

static void destructor(void *value)
{
    destructed += (int)(intptr_t)value;
}

static void *use_key(void *arg)
{
    void *before = pthread_getspecific(key);
    pthread_setspecific(key, arg);
    return pthread_getspecific(key) == arg && before == NULL ? arg : NULL;
}

static void test_once_and_keys(void)
{
    pthread_t t[4];
    for (int i = 0; i < 4; i++)
        CHECK(pthread_create(&t[i], NULL, call_init_once, NULL) == 0);
    for (int i = 0; i < 4; i++) {
        void *r = NULL;
        CHECK(pthread_join(t[i], &r) == 0 && (intptr_t)r == 1);   // done before any returned
    }
    CHECK(once_runs == 1);

    CHECK(pthread_key_create(&key, destructor) == 0);
    CHECK(pthread_setspecific(key, (void *)100) == 0);
    for (int i = 0; i < 3; i++)
        CHECK(pthread_create(&t[i], NULL, use_key, (void *)(intptr_t)(i + 1)) == 0);
    for (int i = 0; i < 3; i++) {
        void *r = NULL;
        CHECK(pthread_join(t[i], &r) == 0 && (intptr_t)r == i + 1);
    }
    CHECK(destructed == 1 + 2 + 3);   // at each thread's end; main's value untouched
    CHECK(pthread_getspecific(key) == (void *)100);
    CHECK(pthread_key_delete(key) == 0);
    CHECK(pthread_key_delete(key) == EINVAL);
    CHECK(pthread_setspecific(key, NULL) == EINVAL);

    pthread_key_t keys[9];
    int made = 0;
    while (made < 9 && pthread_key_create(&keys[made], NULL) == 0)
        made++;
    CHECK(made == 8);
    for (int i = 0; i < made; i++)
        pthread_key_delete(keys[i]);
}

// --- stack size

static void *use_stack(void *arg)
{
    size_t size = (size_t)arg;
    volatile char big[size];
    memset((char *)big, 1, size);
    return (void *)(intptr_t)big[size - 1];
}

static void test_stack_size(void)
{
    pthread_attr_t attr;
    size_t size = 1;
    CHECK(pthread_attr_init(&attr) == 0);
    CHECK(pthread_attr_getstacksize(&attr, &size) == 0 && size == 0);   // not set: main's
    CHECK(pthread_attr_setstacksize(&attr, 2 * 1024 * 1024) == EINVAL);
    CHECK(pthread_attr_setstacksize(&attr, 64 * 1024) == 0);
    CHECK(pthread_attr_getstacksize(&attr, &size) == 0 && size == 64 * 1024);
    pthread_t t;
    void *r = NULL;
    CHECK(pthread_create(&t, &attr, use_stack, (void *)(48 * 1024)) == 0);
    CHECK(pthread_join(t, &r) == 0 && (intptr_t)r == 1);
    CHECK(pthread_attr_destroy(&attr) == 0);
}

// --- not supported

static void test_not_supported(void)
{
    CHECK(pthread_cancel(pthread_self()) == ENOTSUP);
    CHECK(pthread_kill(pthread_self(), 0) == ENOTSUP);
}

// --- C11 threads

static mtx_t c11_lock;
static cnd_t c11_cond;
static int c11_value;
static once_flag c11_once = ONCE_FLAG_INIT;
static int c11_once_runs;
static tss_t c11_key;
static int c11_destructed;

static void c11_init(void)
{
    c11_once_runs++;
}

static void c11_destructor(void *value)
{
    c11_destructed += (int)(intptr_t)value;
}

static int c11_worker(void *arg)
{
    call_once(&c11_once, c11_init);
    tss_set(c11_key, arg);
    mtx_lock(&c11_lock);
    c11_value += (int)(intptr_t)arg;
    cnd_signal(&c11_cond);
    mtx_unlock(&c11_lock);
    return (int)(intptr_t)arg * 10;
}

static int c11_exits(void *arg)
{
    (void)arg;
    thrd_exit(-5);
}

static void test_c11(void)
{
    CHECK(mtx_init(&c11_lock, mtx_plain) == thrd_success);
    CHECK(cnd_init(&c11_cond) == thrd_success);
    CHECK(tss_create(&c11_key, c11_destructor) == thrd_success);
    thrd_t t[3];
    for (int i = 0; i < 3; i++)
        CHECK(thrd_create(&t[i], c11_worker, (void *)(intptr_t)(i + 1)) == thrd_success);
    mtx_lock(&c11_lock);
    while (c11_value != 1 + 2 + 3)
        cnd_wait(&c11_cond, &c11_lock);
    mtx_unlock(&c11_lock);
    for (int i = 0; i < 3; i++) {
        int res = 0;
        CHECK(thrd_join(t[i], &res) == thrd_success && res == (i + 1) * 10);
    }
    CHECK(c11_once_runs == 1);
    CHECK(c11_destructed == 1 + 2 + 3);
    CHECK(thrd_equal(thrd_current(), thrd_current()));

    thrd_t e;
    int res = 0;
    CHECK(thrd_create(&e, c11_exits, NULL) == thrd_success);
    CHECK(thrd_join(e, &res) == thrd_success && res == -5);

    // Timed waits and trylock.
    mtx_t timed;
    CHECK(mtx_init(&timed, mtx_timed | mtx_recursive) == thrd_success);
    CHECK(mtx_lock(&timed) == thrd_success);
    CHECK(mtx_trylock(&timed) == thrd_success);   // recursive
    CHECK(mtx_unlock(&timed) == thrd_success && mtx_unlock(&timed) == thrd_success);
    mtx_destroy(&timed);
    mtx_lock(&c11_lock);
    struct timespec until = in_ms(100);
    CHECK(cnd_timedwait(&c11_cond, &c11_lock, &until) == thrd_timedout);
    mtx_unlock(&c11_lock);

    long start = now_ms();
    struct timespec d = { .tv_sec = 0, .tv_nsec = 120 * 1000000 };
    CHECK(thrd_sleep(&d, NULL) == 0);
    long took = now_ms() - start;
    CHECK(took >= 100 && took < 1000);
    d.tv_nsec = -1;
    CHECK(thrd_sleep(&d, NULL) < -1);
    thrd_yield();

    tss_delete(c11_key);
    cnd_destroy(&c11_cond);
    mtx_destroy(&c11_lock);
}

// --- stdio from several threads at once

static void *print_lines(void *arg)
{
    for (int i = 0; i < 20; i++)
        printf("thread %d line %d\n", (int)(intptr_t)arg, i);
    return NULL;
}

static void test_shared_stdout(void)
{
    // Output to a file in the current directory, so the check doesn't fill
    // the terminal. Skipped where it can't write (/sys).
    FILE *f = freopen("threadtest.out", "w", stdout);
    if (f == NULL) {
        fprintf(stderr, "threadtest: shared stdout not checked (read-only directory)\n");
        return;
    }
    pthread_t t[4];
    for (int i = 0; i < 4; i++)
        CHECK(pthread_create(&t[i], NULL, print_lines, (void *)(intptr_t)i) == 0);
    for (int i = 0; i < 4; i++)
        CHECK(pthread_join(t[i], NULL) == 0);
    // FatFs can't open a file that is open for writing: let go of it first.
    freopen("/dev/null", "w", stdout);
    FILE *in = fopen("threadtest.out", "r");
    CHECK(in != NULL);
    int lines = 0, whole = 0;
    char line[64];
    while (in != NULL && fgets(line, sizeof line, in) != NULL) {
        lines++;
        size_t len = strlen(line);
        whole += strncmp(line, "thread ", 7) == 0 && strstr(line, " line ") != NULL
                 && len > 0 && line[len - 1] == '\n';
    }
    if (in != NULL)
        fclose(in);
    CHECK(lines == 80 && whole == 80);
    remove("threadtest.out");
}

// --- modes for threads.t

static void *exit_seven(void *arg)
{
    (void)arg;
    sleep_ms(100);
    exit(7);
}

static void *spin(void *arg)
{
    (void)arg;
    for (volatile unsigned long i = 0;; i++)
        ;
    return NULL;
}

static void *fault(void *arg)
{
    (void)arg;
    sleep_ms(100);
    *(volatile int *)arg = 1;   // arg is NULL
    return NULL;
}

static void *finish_later(void *arg)
{
    (void)arg;
    sleep_ms(300);
    printf("worker done\n");
    return NULL;
}

static void *sleep_arg_seconds(void *arg)
{
    sleep_ms(1000L * (long)(intptr_t)arg);
    return NULL;
}

static int fill(int n, int seconds)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 16 * 1024);
    pthread_t t[8];
    int started = 0;
    for (int i = 0; i < n && i < 8; i++) {
        int err = pthread_create(&t[i], &attr, sleep_arg_seconds, (void *)(intptr_t)seconds);
        if (err != 0) {
            fprintf(stderr, "threadtest fill: thread %d: %s\n", i + 1, strerror(err));
            break;
        }
        started++;
    }
    pthread_attr_destroy(&attr);
    for (int i = 0; i < started; i++)
        pthread_join(t[i], NULL);
    return started == n ? 0 : 1;
}

static int run_mode(int argc, char **argv)
{
    const char *mode = argv[1];
    pthread_t t;
    if (strcmp(mode, "exit") == 0) {
        pthread_create(&t, NULL, exit_seven, NULL);
        pthread_join(t, NULL);   // never returns: the worker ends the process
        return 1;
    }
    if (strcmp(mode, "mainexit") == 0) {
        pthread_create(&t, NULL, finish_later, NULL);
        thrd_exit(5);   // the process lives on; the last thread's end gives 0
    }
    if (strcmp(mode, "spin") == 0) {
        pthread_create(&t, NULL, spin, NULL);
        sleep_ms(100);
        return 3;
    }
    if (strcmp(mode, "fault") == 0) {
        pthread_create(&t, NULL, fault, NULL);
        pthread_join(t, NULL);
        return 1;
    }
    if (strcmp(mode, "busy") == 0) {
        int n = argc > 2 ? atoi(argv[2]) : 1;
        for (int i = 0; i < n; i++)
            pthread_create(&t, NULL, spin, NULL);
        for (;;)
            sleep(1);
    }
    if (strcmp(mode, "fill") == 0 && argc > 3)
        return fill(atoi(argv[2]), atoi(argv[3]));
    fprintf(stderr, "usage: threadtest [exit|mainexit|spin|fault|busy N|fill N S]\n");
    return 2;
}

// A blocking read() holds its own reference to the file: a close() of the fd
// from another thread must not free it under the reader. The write end stays
// open, so the read blocks until the closer has run; then the write end
// closes and the read sees end of file.
static int race_fds[2];
static volatile int race_read_result = -99;

static void *read_blocked(void *arg)
{
    (void)arg;
    char c;
    race_read_result = (int)read(race_fds[0], &c, 1);
    return NULL;
}

static void test_close_during_read(void)
{
    pthread_t t;
    CHECK(pipe(race_fds) == 0);
    CHECK(pthread_create(&t, NULL, read_blocked, NULL) == 0);
    sleep_ms(100);   // let the reader block
    CHECK(close(race_fds[0]) == 0);
    sleep_ms(50);
    CHECK(close(race_fds[1]) == 0);   // last writer: the reader gets EOF
    CHECK(pthread_join(t, NULL) == 0);
    CHECK(race_read_result == 0);
}

int main(int argc, char **argv)
{
    if (argc > 1)
        return run_mode(argc, argv);
    test_create_join();
    test_detach();
    test_limit();
    test_close_during_read();
    test_mutex_counter();
    test_mutex_kinds();
    test_cond();
    test_once_and_keys();
    test_stack_size();
    test_not_supported();
    test_c11();
    test_shared_stdout();
    fprintf(stderr, "threadtest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
