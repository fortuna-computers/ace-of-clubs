// ptytest: checks pseudo-terminals (task 15.3): openpty, the master and
// slave sides, echo and line editing through a pty, Ctrl-C and Ctrl-D,
// the window size, hang-up both ways, flow control, the limits, and sh
// run on a pty; at the end, that no child is left. Prints one line per failed check and a summary.
//
// Child modes (run on a pty's slave by the tests): "line" (fgets, prints
// "line:TEXT"), "raw" (raw mode, no echo: one read, prints "raw:N:TEXT"),
// "eof" (fgets until end of file; exit code 3 when it got it), "flood N"
// (writes N pattern bytes), "sink N" (raw mode: reads N pattern bytes,
// prints "sink:ok" or "sink:bad").
#include <ace/proc.h>
#include <errno.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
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

#define SELF "/sys/tests/ptytest"

static char pattern_byte(size_t i)
{
    return (char)('a' + i % 26);   // no '\n', '\r' or control characters
}

// --- children -------------------------------------------------------------

static void set_raw(void)
{
    struct termios t;
    tcgetattr(0, &t);
    t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
    t.c_iflag &= ~(tcflag_t)ICRNL;
    tcsetattr(0, TCSANOW, &t);
}

static int child_line(void)
{
    char line[64];
    if (fgets(line, sizeof line, stdin) == NULL)
        return 1;
    line[strcspn(line, "\n")] = '\0';
    printf("line:%s\n", line);
    return 0;
}

static int child_raw(void)
{
    set_raw();
    printf("ready\n");
    fflush(stdout);
    char buf[64];
    ssize_t n = read(0, buf, sizeof buf);
    if (n < 0)
        return 1;
    printf("raw:%d:%.*s\n", (int)n, (int)n, buf);
    return 0;
}

static int child_eof(void)
{
    char line[64];
    while (fgets(line, sizeof line, stdin) != NULL)
        ;
    return feof(stdin) ? 3 : 1;
}

static int child_flood(size_t n)
{
    static char chunk[1000];
    for (size_t done = 0; done < n;) {
        size_t len = n - done < sizeof chunk ? n - done : sizeof chunk;
        for (size_t i = 0; i < len; i++)
            chunk[i] = pattern_byte(done + i);
        ssize_t w = write(1, chunk, len);
        if (w <= 0)
            return 1;
        done += (size_t)w;
    }
    return 0;
}

static int child_sink(size_t n)
{
    set_raw();
    printf("ready\n");
    fflush(stdout);
    bool ok = true;
    char buf[256];
    for (size_t got = 0; got < n;) {
        ssize_t r = read(0, buf, sizeof buf);
        if (r <= 0)
            return 1;
        for (ssize_t i = 0; i < r; i++)
            if (buf[i] != pattern_byte(got + (size_t)i))
                ok = false;
        got += (size_t)r;
    }
    printf("sink:%s\n", ok ? "ok" : "bad");
    return 0;
}

// --- helpers --------------------------------------------------------------

// Spawn path with the pty's slave as 0, 1 and 2, in a new process group
// when own_group. Returns the pid or -1.
static int spawn_on(int slave, const char *path, char *const argv[], bool own_group)
{
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&attr);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_adddup2(&fa, slave, fd);
    if (own_group) {
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attr, 0);
    }
    pid_t pid;
    int err = posix_spawn(&pid, path, &fa, &attr, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    return err == 0 ? pid : -1;
}

static int wait_code(int pid)
{
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Read from the master into buf (NUL-terminated) until needle shows up,
// the read fails (*err: its errno) or ms pass with nothing new. Returns
// the bytes read.
static size_t read_until(int master, char *buf, size_t size, const char *needle,
                         int ms, int *err)
{
    size_t len = 0;
    *err = 0;
    buf[0] = '\0';
    while (len + 1 < size && (needle == NULL || strstr(buf, needle) == NULL)) {
        struct pollfd p = { .fd = master, .events = POLLIN };
        if (poll(&p, 1, ms) <= 0)
            break;
        ssize_t n = read(master, buf + len, size - 1 - len);
        if (n < 0) {
            *err = errno;
            break;
        }
        if (n == 0)
            break;
        len += (size_t)n;
        buf[len] = '\0';
    }
    return len;
}

// Read everything until the master reports EIO (all slave fds closed).
static bool drain_to_eio(int master, char *buf, size_t size)
{
    int err;
    read_until(master, buf, size, NULL, 3000, &err);
    return err == EIO;
}

static char out[2048];

// --- tests ----------------------------------------------------------------

static void test_open(void)
{
    int m = -1, s = -1;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    CHECK(m >= 3 && s == m + 1);
    CHECK(isatty(s) && !isatty(m));
    struct winsize ws = { 0 };
    CHECK(ioctl(s, TIOCGWINSZ, &ws) == 0 && ws.ws_row == 24 && ws.ws_col == 80);
    close(m);
    close(s);

    char name[32];
    int m2, s2;
    errno = 0;
    CHECK(openpty(&m2, &s2, name, NULL, NULL) == -1 && errno == EINVAL);

    struct winsize want = { .ws_row = 20, .ws_col = 50 };
    CHECK(openpty(&m, &s, NULL, NULL, &want) == 0);
    ws = (struct winsize){ 0 };
    CHECK(ioctl(s, TIOCGWINSZ, &ws) == 0 && ws.ws_row == 20 && ws.ws_col == 50);
    ws = (struct winsize){ 0 };
    CHECK(ioctl(m, TIOCGWINSZ, &ws) == 0 && ws.ws_row == 20 && ws.ws_col == 50);
    close(m);
    close(s);

    struct winsize bad = { .ws_row = 0, .ws_col = 80 };
    errno = 0;
    CHECK(openpty(&m, &s, NULL, NULL, &bad) == -1 && errno == EINVAL);
}

static void test_hello(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "hello", NULL };
    int pid = spawn_on(s, "/sys/tests/hello", argv, false);
    CHECK(pid > 0);
    close(s);
    struct pollfd p = { .fd = m, .events = POLLIN };
    CHECK(poll(&p, 1, 3000) == 1 && (p.revents & POLLIN));
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(strstr(out, "Hello, world!\r\n") != NULL);
    CHECK(strstr(out, "argv[0] = \"hello\"\r\n") != NULL);
    CHECK(wait_code(pid) == 0);
    p.revents = 0;
    CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLHUP) && !(p.revents & POLLIN));
    char c;
    errno = 0;
    CHECK(read(m, &c, 1) == -1 && errno == EIO);
    errno = 0;
    CHECK(write(m, "x", 1) == -1 && errno == EIO);
    close(m);
}

static void test_echo_and_line(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "ptytest", "line", NULL };
    int pid = spawn_on(s, SELF, argv, false);
    CHECK(pid > 0);
    close(s);
    CHECK(write(m, "abd\x7f" "c\r", 6) == 6);   // Backspace edits the line
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(strstr(out, "abd\b \bc\r\n") != NULL);   // the echo, the erase
    CHECK(strstr(out, "line:abc\r\n") != NULL);
    CHECK(wait_code(pid) == 0);
    close(m);
}

static void test_raw(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "ptytest", "raw", NULL };
    int pid = spawn_on(s, SELF, argv, false);
    CHECK(pid > 0);
    close(s);
    int err;
    read_until(m, out, sizeof out, "ready\r\n", 3000, &err);
    CHECK(strcmp(out, "ready\r\n") == 0);
    CHECK(write(m, "x", 1) == 1);   // no newline: raw mode hands it on
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(strcmp(out, "raw:1:x\r\n") == 0);   // and no echo
    CHECK(wait_code(pid) == 0);
    close(m);
}

static void test_ctrl_d(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "ptytest", "eof", NULL };
    int pid = spawn_on(s, SELF, argv, false);
    CHECK(pid > 0);
    close(s);
    CHECK(write(m, "one\r\x04", 5) == 5);
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(wait_code(pid) == 3);
    close(m);
}

static void test_ctrl_c(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "count", "100", NULL };
    int pid = spawn_on(s, "/sys/tests/count", argv, true);
    CHECK(pid > 0);
    CHECK(tcsetpgrp(s, pid) == 0 && tcgetpgrp(s) == pid);
    int err;
    read_until(m, out, sizeof out, "1\r\n", 3000, &err);
    CHECK(strstr(out, "1\r\n") != NULL);
    CHECK(write(m, "\x03", 1) == 1);
    CHECK(wait_code(pid) == 130);
    read_until(m, out, sizeof out, "^C\r\n", 1000, &err);
    CHECK(strstr(out, "^C\r\n") != NULL);
    close(s);
    close(m);
}

static void test_window_size(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    struct winsize ws = { .ws_row = 30, .ws_col = 100 };
    CHECK(ioctl(m, TIOCSWINSZ, &ws) == 0);
    char *argv[] = { "winsize", NULL };
    int pid = spawn_on(s, "/sys/tests/winsize", argv, false);
    CHECK(pid > 0);
    ws = (struct winsize){ .ws_row = 1, .ws_col = 999 };   // the slave side may set it too
    CHECK(wait_code(pid) == 0);
    CHECK(ioctl(s, TIOCSWINSZ, &ws) == 0);
    close(s);
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(strcmp(out, "30 rows, 100 columns\r\n") == 0);
    ws = (struct winsize){ 0 };
    CHECK(ioctl(m, TIOCGWINSZ, &ws) == 0 && ws.ws_row == 1 && ws.ws_col == 999);
    struct winsize bad[] = { { 0, 80, 0, 0 }, { 24, 0, 0, 0 }, { 1000, 80, 0, 0 },
                             { 24, 1000, 0, 0 } };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        errno = 0;
        CHECK(ioctl(m, TIOCSWINSZ, &bad[i]) == -1 && errno == EINVAL);
    }
    close(m);
    // The UART terminal's size comes from the terminal: not settable.
    if (isatty(0)) {
        struct winsize mine;
        CHECK(ioctl(0, TIOCGWINSZ, &mine) == 0);
        errno = 0;
        CHECK(ioctl(0, TIOCSWINSZ, &mine) == -1 && errno == ENOTTY);
    }
}

static void test_hang_up(void)
{
    // The foreground group ends with SIGHUP (129).
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *count[] = { "count", "100", NULL };
    int pid = spawn_on(s, "/sys/tests/count", count, true);
    CHECK(pid > 0);
    CHECK(tcsetpgrp(s, pid) == 0);
    close(s);
    int err;
    read_until(m, out, sizeof out, "1\r\n", 3000, &err);
    close(m);
    CHECK(wait_code(pid) == 129);

    // A reader outside the foreground group gets end of file.
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *eof[] = { "ptytest", "eof", NULL };
    pid = spawn_on(s, SELF, eof, false);
    CHECK(pid > 0);
    usleep(300 * 1000);   // let it block in its read
    close(m);
    CHECK(wait_code(pid) == 3);
    // The parent's own slave fd: end of file, writes EIO, POLLHUP.
    char c;
    CHECK(read(s, &c, 1) == 0);
    errno = 0;
    CHECK(write(s, "x", 1) == -1 && errno == EIO);
    struct pollfd p = { .fd = s, .events = POLLIN | POLLOUT };
    CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLHUP) && (p.revents & POLLIN)
          && !(p.revents & POLLOUT));
    struct termios t;
    CHECK(tcgetattr(s, &t) == 0 && tcsetattr(s, TCSANOW, &t) == 0);
    close(s);
}

static void test_flow(void)
{
    // A child's 20 KB through the 4 KB buffer, read slowly: all, in order.
    enum { FLOOD = 20000, SINK = 3000 };
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *flood[] = { "ptytest", "flood", "20000", NULL };
    int pid = spawn_on(s, SELF, flood, false);
    CHECK(pid > 0);
    close(s);
    size_t got = 0;
    bool in_order = true;
    char buf[256];
    for (;;) {
        usleep(10 * 1000);
        ssize_t n = read(m, buf, sizeof buf);
        if (n <= 0)
            break;
        for (ssize_t i = 0; i < n; i++)
            if (buf[i] != pattern_byte(got + (size_t)i))
                in_order = false;
        got += (size_t)n;
    }
    CHECK(errno == EIO);
    CHECK(got == FLOOD && in_order);
    CHECK(wait_code(pid) == 0);
    close(m);

    // 3 KB typed in one write to a raw-mode child: the write waits for room.
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *sink[] = { "ptytest", "sink", "3000", NULL };
    pid = spawn_on(s, SELF, sink, false);
    CHECK(pid > 0);
    close(s);
    int err;
    read_until(m, out, sizeof out, "ready\r\n", 3000, &err);
    static char typed[SINK];
    for (size_t i = 0; i < sizeof typed; i++)
        typed[i] = pattern_byte(i);
    CHECK(write(m, typed, sizeof typed) == SINK);
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(strstr(out, "sink:ok\r\n") != NULL);
    CHECK(wait_code(pid) == 0);
    close(m);

    // Canonical mode, no newline, no reader: 2 KB do not hang (the line
    // fills, the rest rings the bell and is dropped).
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    static char line[2048];
    memset(line, 'a', sizeof line);
    CHECK(write(m, line, sizeof line) == (ssize_t)sizeof line);
    read_until(m, out, sizeof out, NULL, 200, &err);
    CHECK(strchr(out, '\a') != NULL);
    close(s);
    close(m);
}

static void test_killed_writer(void)
{
    // A child blocked writing to a full buffer no one reads is killed cleanly.
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *flood[] = { "ptytest", "flood", "100000", NULL };
    int pid = spawn_on(s, SELF, flood, false);
    CHECK(pid > 0);
    close(s);
    usleep(500 * 1000);
    CHECK(kill(pid, SIGKILL) == 0);
    CHECK(wait_code(pid) == 137);
    char buf[512];
    ssize_t n;
    size_t got = 0;
    while ((n = read(m, buf, sizeof buf)) > 0)
        got += (size_t)n;
    CHECK(n == -1 && errno == EIO && got == 4096);
    close(m);
}

static void test_limits(void)
{
    // 8 ptys at once (masters only: a closed slave side does not free one).
    int masters[8];
    int open_count = 0;
    for (int i = 0; i < 8; i++) {
        int m, s;
        if (openpty(&m, &s, NULL, NULL, NULL) != 0)
            break;
        close(s);
        masters[open_count++] = m;
    }
    CHECK(open_count == 8);
    int m, s;
    errno = 0;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == -1 && errno == ENOSPC);
    close(masters[--open_count]);
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    close(m);
    close(s);
    while (open_count > 0)
        close(masters[--open_count]);

    // Fds run out: EMFILE, and nothing is left behind.
    int fillers[16];
    int filled = 0;
    for (;;) {
        int fd = dup(1);
        if (fd < 0)
            break;
        fillers[filled++] = fd;
    }
    close(fillers[--filled]);   // one fd free: openpty needs two
    errno = 0;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == -1 && errno == EMFILE);
    while (filled > 0)
        close(fillers[--filled]);
    for (int i = 0; i < 8; i++) {
        if (openpty(&m, &s, NULL, NULL, NULL) != 0)
            break;
        close(s);
        masters[open_count++] = m;
    }
    CHECK(open_count == 8);
    while (open_count > 0)
        close(masters[--open_count]);
}

static void test_sh(void)
{
    int m, s;
    CHECK(openpty(&m, &s, NULL, NULL, NULL) == 0);
    char *argv[] = { "sh", NULL };
    int pid = spawn_on(s, "/sys/sh/sh", argv, true);
    CHECK(pid > 0);
    close(s);
    int err;
    read_until(m, out, sizeof out, "$ ", 3000, &err);   // the first prompt
    CHECK(write(m, "echo h''i\r", 10) == 10);
    read_until(m, out, sizeof out, "\r\nhi\r\n", 3000, &err);
    CHECK(strstr(out, "\r\nhi\r\n") != NULL);
    CHECK(write(m, "exit\r", 5) == 5);
    CHECK(drain_to_eio(m, out, sizeof out));
    CHECK(wait_code(pid) == 0);
    close(m);
}

// Every child was waited for: none is left, running or ended.
static void test_no_children(void)
{
    ace_proc_info_t list[16];
    int n = ace_proc_list(list, 16);
    int children = 0;
    for (int i = 0; i < n; i++)
        if (list[i].parent == getpid())
            children++;
    CHECK(n > 0 && children == 0);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "line") == 0)
        return child_line();
    if (argc == 2 && strcmp(argv[1], "raw") == 0)
        return child_raw();
    if (argc == 2 && strcmp(argv[1], "eof") == 0)
        return child_eof();
    if (argc == 3 && strcmp(argv[1], "flood") == 0)
        return child_flood((size_t)atol(argv[2]));
    if (argc == 3 && strcmp(argv[1], "sink") == 0)
        return child_sink((size_t)atol(argv[2]));

    test_open();
    test_hello();
    test_echo_and_line();
    test_raw();
    test_ctrl_d();
    test_ctrl_c();
    test_window_size();
    test_hang_up();
    test_flow();
    test_killed_writer();
    test_limits();
    test_sh();
    test_no_children();
    printf("ptytest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
