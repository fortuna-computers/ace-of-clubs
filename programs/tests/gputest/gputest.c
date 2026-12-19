// gputest: checks the graphics card's fds (task 9.0.1): ace_gpu_open's
// rules, echo and info round trips, poll and O_NONBLOCK, a big write, frame
// pacing with fc_swap + fc_echo, two writers whose writes stay whole, and
// the card back in terminal mode after the last close, a crash and a kill.
// Needs the card. Prints one line per failed check and a summary.
// gputest child ID: writes 200 buffers of drawing + fc_echo(ID).
// gputest crash: faults holding the events fd, in graphics mode.
// gputest speed: writes 4 full 640x480 screens of raw pixels, then an echo, and
// times it (the SPI link's speed and integrity; exit 0 only with "echo ok").
// gputest hold: in graphics mode, says "ready" and waits in read() forever.
#include <ace/gpu.h>
#include <errno.h>
#include <fcntl.h>
#include <fortuna_client.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

#define WRITERS        2
#define WRITES         200
#define DRAWING_BYTES  500
#define FRAMES         30

// ---- Building commands ----------------------------------------------------

typedef struct {
    uint8_t b[1024];
    size_t n;
} cmd_t;

static void add(cmd_t *c, int k)
{
    if (k < 0) {
        fprintf(stderr, "gputest: command buffer full\n");
        exit(3);
    }
    c->n += (size_t)k;
}

// ADD(c, fc_line, x0, y0, ...): append one command to c.
#define ADD(c, fn, ...) add(&(c), fn((c).b + (c).n, sizeof (c).b - (c).n __VA_OPT__(,) __VA_ARGS__))

static bool send(int fd, const cmd_t *c)
{
    return write(fd, c->b, c->n) == (ssize_t)c->n;
}

static bool send_mode(int fd, FcMode mode)
{
    cmd_t c = { 0 };
    ADD(c, fc_mode_switch, mode, FC_RESOLUTION_320X240);
    return send(fd, &c);
}

// ---- Reading events ---------------------------------------------------------

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Bytes read but not parsed yet: a read gives several whole events.
static FcParser parser;
static uint8_t pending[256];
static size_t pending_len, pending_pos;
static int stream_errors;   // FC_EV_ERROR seen

// The next event within timeout_ms (0: only what is there now).
static bool next_event(int fd, FcEvent *ev, int timeout_ms)
{
    long end = now_ms() + timeout_ms;
    for (;;) {
        while (pending_pos < pending_len) {
            if (fc_parser_feed(&parser, pending[pending_pos++], ev)) {
                if (ev->type == FC_EV_ERROR)
                    stream_errors++;
                return true;
            }
        }
        long left = end - now_ms();
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, left > 0 ? (int)left : 0) != 1)
            return false;
        ssize_t n = read(fd, pending, sizeof pending);
        if (n <= 0)
            return false;
        pending_len = (size_t)n;
        pending_pos = 0;
    }
}

// Forget what was read but not parsed (before reading a new fd).
static void reader_reset(void)
{
    fc_parser_init(&parser);
    pending_len = pending_pos = 0;
}

static void drain(int fd)
{
    FcEvent ev;
    while (next_event(fd, &ev, 0))
        ;
}

// Wait for the echo of byte, skipping other events. Its arrival time in *at.
static bool wait_echo(int fd, uint8_t byte, int timeout_ms, long *at)
{
    long end = now_ms() + timeout_ms;
    FcEvent ev;
    while (next_event(fd, &ev, (int)(end - now_ms() > 0 ? end - now_ms() : 0))) {
        if (ev.type == FC_EV_ECHO && ev.echo == byte) {
            if (at != NULL)
                *at = now_ms();
            return true;
        }
    }
    return false;
}

static bool echo(int fd, uint8_t byte, int timeout_ms)
{
    cmd_t c = { 0 };
    ADD(c, fc_echo, byte);
    return send(fd, &c) && wait_echo(fd, byte, timeout_ms, NULL);
}

static bool query_info(int fd, FcInfo *info)
{
    cmd_t c = { 0 };
    ADD(c, fc_info);
    if (!send(fd, &c))
        return false;
    FcEvent ev;
    while (next_event(fd, &ev, 500)) {
        if (ev.type == FC_EV_INFO) {
            *info = ev.info;
            return true;
        }
    }
    return false;
}

// ---- Checks -------------------------------------------------------------------

static void test_open_rules(int ev_fd)
{
    errno = 0;
    CHECK(ace_gpu_open(ACE_GPU_EVENTS) == -1 && errno == EBUSY);
    int w = ace_gpu_open(0);
    CHECK(w >= 3 && w != ev_fd);
    char byte;
    errno = 0;
    CHECK(read(w, &byte, 1) == -1 && errno == EBADF);
    CHECK(write(w, "", 0) == 0);
    CHECK(close(w) == 0);
    errno = 0;
    CHECK(ace_gpu_open(2) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_gpu_terminal_mode() == -1 && errno == EBUSY);
}

static void test_echo_and_info(int fd)
{
    drain(fd);
    CHECK(echo(fd, 0x5A, 100));
    // 20 echoes in one write come back in order.
    cmd_t c = { 0 };
    for (int i = 0; i < 20; i++)
        ADD(c, fc_echo, (uint8_t)(0x10 + i));
    CHECK(send(fd, &c));
    int in_order = 0;
    FcEvent ev;
    while (in_order < 20 && next_event(fd, &ev, 500)) {
        if (ev.type == FC_EV_ECHO && ev.echo == 0x10 + in_order)
            in_order++;
        else if (ev.type == FC_EV_ECHO)
            break;
    }
    CHECK(in_order == 20);
    FcInfo info;
    CHECK(query_info(fd, &info));
    if (info.protocol_version != FC_PROTOCOL_VERSION || info.mode != FC_MODE_TERMINAL)
        fprintf(stderr, "gputest: info answer protocol %u mode %u\n", (unsigned)info.protocol_version,
                (unsigned)info.mode);
    CHECK(info.protocol_version == FC_PROTOCOL_VERSION);
    CHECK(info.mode == FC_MODE_TERMINAL);
}

static void test_poll_and_nonblock(int fd)
{
    drain(fd);
    struct pollfd p = { .fd = fd, .events = POLLIN | POLLOUT };
    CHECK(poll(&p, 1, 0) == 1 && p.revents == POLLOUT);
    CHECK(fcntl(fd, F_SETFL, O_NONBLOCK) == 0);
    CHECK((fcntl(fd, F_GETFL) & O_NONBLOCK) != 0);
    uint8_t buf[32];
    errno = 0;
    CHECK(read(fd, buf, sizeof buf) == -1 && errno == EAGAIN);
    cmd_t c = { 0 };
    ADD(c, fc_echo, 0x33);
    CHECK(send(fd, &c));
    p.events = POLLIN;
    p.revents = 0;
    CHECK(poll(&p, 1, 200) == 1 && (p.revents & POLLIN) != 0);
    // An echo is 3 bytes: 2 don't hold it, and nothing is taken.
    errno = 0;
    CHECK(read(fd, buf, 2) == -1 && errno == EINVAL);
    CHECK(read(fd, buf, sizeof buf) == 3 && buf[0] == FC_EV_ECHO && buf[2] == 0x33);
    CHECK(fcntl(fd, F_SETFL, 0) == 0);
}

static void test_big_write(int fd)
{
    drain(fd);
    CHECK(send_mode(fd, FC_MODE_SINGLE));
    enum { W = 320, H = 240 };
    size_t size = 9 + (W + 1) / 2 * H;
    uint8_t *pixels = malloc((W + 1) / 2 * H);
    uint8_t *buf = malloc(size);
    CHECK(pixels != NULL && buf != NULL);
    if (pixels == NULL || buf == NULL) {
        free(pixels);
        free(buf);
        return;
    }
    for (int y = 0; y < H; y++)   // vertical stripes, a color per 16 pixels
        for (int x = 0; x < W / 2; x++)
            pixels[y * (W / 2) + x] = (uint8_t)(((x / 8) % 16) * 0x11);
    int n = fc_raw_pixels(buf, size, 0, 0, W, H, pixels);
    CHECK(n == (int)size);
    CHECK(write(fd, buf, size) == (ssize_t)size);
    CHECK(echo(fd, 0x44, 3000));
    free(pixels);
    free(buf);
}

// fc_swap holds every later command until the VSync: echoes after swaps
// come one frame apart (60 Hz: 16.7 ms).
static void test_frame_sync(int fd)
{
    drain(fd);
    CHECK(send_mode(fd, FC_MODE_SINGLE));
    CHECK(echo(fd, 0x55, 1000));   // the mode switch is done
    cmd_t c = { 0 };
    for (int i = 0; i < FRAMES; i++) {
        ADD(c, fc_swap);
        ADD(c, fc_echo, (uint8_t)i);
    }
    CHECK(send(fd, &c));
    long first = 0, last = 0;
    int got = 0;
    for (int i = 0; i < FRAMES; i++) {
        long at;
        if (!wait_echo(fd, (uint8_t)i, 200, &at))
            break;
        if (i == 0)
            first = at;
        last = at;
        got++;
    }
    CHECK(got == FRAMES);
    double gap = got > 1 ? (double)(last - first) / (got - 1) : 0;
    printf("gputest: %d frames, %.1f ms apart\n", got, gap);
    CHECK(gap >= 15.0 && gap <= 18.0);
}

// Four screens of stripes (a color per 16 pixels, shifted each screen), then an echo
// with a counter: lost bytes desync the card's parser, so the echo does not come.
static int speed_test(void)
{
    enum { W = 640, H = 480, SCREENS = 4 };
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0) {
        printf("gputest speed: no graphics card (%s)\n", strerror(errno));
        return 1;
    }
    size_t row = (W + 1) / 2, size = 9 + row * H;
    uint8_t *pixels = malloc(row * H), *buf = malloc(size);
    if (pixels == NULL || buf == NULL) {
        printf("gputest speed: out of memory\n");
        return 1;
    }
    FcInfo info = { 0 };
    drain(fd);
    bool have_info = query_info(fd, &info);
    cmd_t c = { 0 };
    ADD(c, fc_mode_switch, FC_MODE_SINGLE, FC_RESOLUTION_640X480);
    bool ok = send(fd, &c) && echo(fd, 0x70, 1000);
    size_t total = 0;
    long start = now_ms();
    for (int s = 0; ok && s < SCREENS; s++) {
        for (int y = 0; y < H; y++)
            for (int x = 0; x < (int)row; x++)
                pixels[y * row + x] = (uint8_t)((((x / 8) + s) % 16) * 0x11);
        ok = fc_raw_pixels(buf, size, 0, 0, W, H, pixels) == (int)size
             && write(fd, buf, size) == (ssize_t)size;
        total += size;
    }
    bool echoed = false;
    if (ok) {
        static uint8_t counter = 0x80;
        counter++;
        echoed = echo(fd, counter, 2000);
    }
    long ms = now_ms() - start;
    if (ms < 1)
        ms = 1;
    printf("gputest speed: %zu bytes in %.1f s, %ld KB/s (card advertises %u kHz); echo %s\n", total,
           ms / 1000.0, (long)(total * 1000 / 1024 / (size_t)ms), have_info ? info.max_spi_clock_khz : 0u,
           echoed ? "ok" : ok ? "missing" : "bad");
    close(fd);   // back to terminal mode
    free(pixels);
    free(buf);
    return echoed ? 0 : 1;
}

static int spawn(char *const argv[], const posix_spawn_file_actions_t *actions)
{
    pid_t pid;
    int err = posix_spawn(&pid, "/sys/tests/gputest", actions, NULL, argv, environ);
    return err == 0 ? pid : -1;
}

static int wait_code(int pid)
{
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Two processes write [drawing, echo(id)] 200 times each: each write
// reaches the card whole, so every echo comes back and the stream stays in
// step.
static void test_whole_writes(int fd)
{
    drain(fd);
    CHECK(send_mode(fd, FC_MODE_SINGLE));
    stream_errors = 0;
    int pids[WRITERS];
    for (int i = 0; i < WRITERS; i++) {
        char id[4];
        snprintf(id, sizeof id, "%d", i + 1);
        char *argv[] = { "gputest", "child", id, NULL };
        pids[i] = spawn(argv, NULL);
        CHECK(pids[i] > 0);
    }
    int echoes[WRITERS + 1] = { 0 };
    int total = 0;
    FcEvent ev;
    while (total < WRITERS * WRITES && next_event(fd, &ev, 10000)) {
        if (ev.type == FC_EV_ECHO && ev.echo >= 1 && ev.echo <= WRITERS) {
            echoes[ev.echo]++;
            total++;
        }
    }
    for (int i = 0; i < WRITERS; i++) {
        CHECK(pids[i] <= 0 || wait_code(pids[i]) == 0);
        CHECK(echoes[i + 1] == WRITES);
    }
    printf("gputest: %d echoes from %d writers\n", total, WRITERS);
    CHECK(stream_errors == 0);
    CHECK(echo(fd, 0x77, 500));
    FcInfo info;
    CHECK(query_info(fd, &info));
}

static int child_writer(int id)
{
    int fd = ace_gpu_open(0);
    if (fd < 0)
        return 1;
    cmd_t c = { 0 };
    for (int i = 0; c.n < DRAWING_BYTES; i++)
        ADD(c, fc_line, (int16_t)(i * 3), (int16_t)(id * 40), (int16_t)(319 - i * 3),
            (int16_t)(id * 40 + 30), (uint8_t)(id + i));
    ADD(c, fc_echo, (uint8_t)id);
    for (int i = 0; i < WRITES; i++) {
        if (!send(fd, &c))
            return 2;
    }
    return 0;
}

// The card's mode as an events fd opened now sees it.
static int card_mode(void)
{
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0)
        return -1;
    reader_reset();
    FcInfo info;
    int mode = query_info(fd, &info) ? info.mode : -1;
    close(fd);
    return mode;
}

static void test_last_close(void)
{
    int fd = ace_gpu_open(0);
    CHECK(fd >= 3);
    CHECK(send_mode(fd, FC_MODE_SINGLE));
    CHECK(close(fd) == 0);
    CHECK(card_mode() == FC_MODE_TERMINAL);
}

static void test_crash(void)
{
    char *argv[] = { "gputest", "crash", NULL };
    int pid = spawn(argv, NULL);
    CHECK(pid > 0);
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == 139);
    CHECK(card_mode() == FC_MODE_TERMINAL);   // also: the events role is free again
}

static int child_crash(void)
{
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0 || !send_mode(fd, FC_MODE_SINGLE))
        return 1;
    volatile int *bad = NULL;
    *bad = 1;
    return 2;
}

static void test_kill(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    char *argv[] = { "gputest", "hold", NULL };
    int pid = spawn(argv, &fa);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    CHECK(pid > 0);
    char ready[8] = { 0 };
    CHECK(read(p[0], ready, sizeof ready - 1) > 0 && strncmp(ready, "ready", 5) == 0);
    close(p[0]);
    CHECK(kill(pid, SIGKILL) == 0);
    CHECK(wait_code(pid) == 128 + SIGKILL);
    // Seen once in a full battery run (card_mode() was not TERMINAL right after
    // the kill, not reproduced in 8 isolated runs): allow the card up to 1 s.
    int mode = card_mode();
    for (int i = 0; i < 10 && mode != FC_MODE_TERMINAL; i++) {
        usleep(100 * 1000);
        mode = card_mode();
    }
    CHECK(mode == FC_MODE_TERMINAL);
}

static int child_hold(void)
{
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0 || !send_mode(fd, FC_MODE_SINGLE))
        return 1;
    printf("ready\n");
    fflush(stdout);
    uint8_t buf[64];
    for (;;)
        read(fd, buf, sizeof buf);
}

int main(int argc, char **argv)
{
    reader_reset();
    if (argc == 3 && strcmp(argv[1], "child") == 0)
        return child_writer(atoi(argv[2]));
    if (argc == 2 && strcmp(argv[1], "crash") == 0)
        return child_crash();
    if (argc == 2 && strcmp(argv[1], "hold") == 0)
        return child_hold();
    if (argc == 2 && strcmp(argv[1], "speed") == 0)
        return speed_test();

    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    CHECK(fd >= 3);
    if (fd < 0) {
        printf("gputest: no graphics card (%s)\n", strerror(errno));
        printf("gputest: %d passed, %d failed\n", passed, failed);
        return 1;
    }
    test_open_rules(fd);
    test_echo_and_info(fd);
    test_poll_and_nonblock(fd);
    test_big_write(fd);
    test_frame_sync(fd);
    test_whole_writes(fd);
    CHECK(close(fd) == 0);
    test_last_close();
    test_crash();
    test_kill();
    printf("gputest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
