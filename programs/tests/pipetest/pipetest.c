// pipetest: checks pipes (task 2.4) within one process: pipe(), reads and
// writes, end of file, wrong-way use, stdio on a pipe, O_NONBLOCK on each
// end (18.14.1), running out of fds.
// Prints one line per failed check and a summary.
// pipetest broken: writes to a pipe whose read end is closed; the kernel
// ends it with exit code 141 (SIGPIPE on Unix).
// pipetest block: fills its own pipe and writes more, so it waits forever;
// Ctrl-C must stop it (exit 130).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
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

static void test_read_write(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    CHECK(p[0] == 3 && p[1] == 4);   // the lowest free fds
    CHECK(!isatty(p[0]) && !isatty(p[1]));
    errno = 0;
    CHECK(lseek(p[0], 0, SEEK_SET) == -1 && errno == ESPIPE);
    CHECK(write(p[1], "hello", 5) == 5);
    char buf[16] = "";
    CHECK(read(p[0], buf, 2) == 2 && memcmp(buf, "he", 2) == 0);
    CHECK(read(p[0], buf, sizeof buf) == 3 && memcmp(buf, "llo", 3) == 0);
    errno = 0;
    CHECK(write(p[0], "x", 1) == -1 && errno == EBADF);
    errno = 0;
    CHECK(read(p[1], buf, 1) == -1 && errno == EBADF);
    // Data written before the write end closes is still read, then EOF.
    CHECK(write(p[1], "bye", 3) == 3);
    CHECK(close(p[1]) == 0);
    CHECK(read(p[0], buf, sizeof buf) == 3);
    CHECK(read(p[0], buf, sizeof buf) == 0);
    CHECK(read(p[0], buf, sizeof buf) == 0);
    CHECK(close(p[0]) == 0);
}

static void test_full_buffer(void)
{
    // 4 KB fit without a reader; written in pieces, read back in order.
    int p[2];
    CHECK(pipe(p) == 0);
    static char out[4096], in[4096];
    for (size_t i = 0; i < sizeof out; i++)
        out[i] = (char)(i * 7);
    for (size_t at = 0; at < sizeof out; at += 1000) {
        size_t n = sizeof out - at < 1000 ? sizeof out - at : 1000;
        CHECK(write(p[1], out + at, n) == (ssize_t)n);
    }
    size_t got = 0;
    while (got < sizeof in) {
        ssize_t n = read(p[0], in + got, sizeof in - got);
        CHECK(n > 0);
        if (n <= 0)
            break;
        got += (size_t)n;
    }
    CHECK(memcmp(in, out, sizeof in) == 0);
    close(p[0]);
    close(p[1]);
}

static void test_stdio(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    FILE *w = fdopen(p[1], "w");
    FILE *r = fdopen(p[0], "r");
    CHECK(w != NULL && r != NULL);
    if (w == NULL || r == NULL)
        return;
    CHECK(fileno(w) == p[1] && fileno(r) == p[0]);
    fprintf(w, "line %d\nline %d\n", 1, 2);
    CHECK(fclose(w) == 0);   // flushes, and closes the write end
    char line[32];
    CHECK(fgets(line, sizeof line, r) != NULL && strcmp(line, "line 1\n") == 0);
    CHECK(fgets(line, sizeof line, r) != NULL && strcmp(line, "line 2\n") == 0);
    CHECK(fgets(line, sizeof line, r) == NULL && feof(r));
    CHECK(fclose(r) == 0);
}

// O_NONBLOCK is each end's own: an empty read end and a full write end
// answer EAGAIN instead of waiting; a write that partly fits returns what fit.
static void test_nonblock(void)
{
    int p[2];
    CHECK(pipe(p) == 0);
    CHECK((fcntl(p[0], F_GETFL) & O_ACCMODE) == O_RDONLY);
    CHECK((fcntl(p[1], F_GETFL) & O_ACCMODE) == O_WRONLY);
    CHECK((fcntl(p[0], F_GETFL) & O_NONBLOCK) == 0);
    CHECK(fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK) == 0);
    CHECK((fcntl(p[0], F_GETFL) & O_NONBLOCK) != 0);
    CHECK((fcntl(p[1], F_GETFL) & O_NONBLOCK) == 0);   // the other end keeps its own
    char buf[16];
    errno = 0;
    CHECK(read(p[0], buf, sizeof buf) == -1 && errno == EAGAIN);
    CHECK(write(p[1], "ab", 2) == 2);
    CHECK(read(p[0], buf, sizeof buf) == 2 && memcmp(buf, "ab", 2) == 0);
    errno = 0;
    CHECK(read(p[0], buf, sizeof buf) == -1 && errno == EAGAIN);
    int d = dup(p[0]);   // a dup shares the flag, as on Unix
    CHECK(d >= 0 && (fcntl(d, F_GETFL) & O_NONBLOCK) != 0);
    close(d);

    static char fill[4096 + 100];
    CHECK(fcntl(p[1], F_SETFL, O_NONBLOCK) == 0);
    CHECK(write(p[1], fill, 4000) == 4000);
    CHECK(write(p[1], fill, 1000) == 96);              // more than 512: what fits
    errno = 0;
    CHECK(write(p[1], fill, 1) == -1 && errno == EAGAIN);
    CHECK(read(p[0], fill, 100) == 100);
    errno = 0;
    CHECK(write(p[1], fill, 200) == -1 && errno == EAGAIN);   // up to 512: whole or nothing
    CHECK(write(p[1], fill, 100) == 100);

    // Cleared again: back to waiting (only checked where it can't wait).
    CHECK(fcntl(p[0], F_SETFL, 0) == 0);
    CHECK((fcntl(p[0], F_GETFL) & O_NONBLOCK) == 0);
    CHECK(read(p[0], fill, sizeof fill) == 4096);
    CHECK(close(p[1]) == 0);
    CHECK(read(p[0], buf, sizeof buf) == 0);           // end of file, not EAGAIN
    CHECK(close(p[0]) == 0);
}

static void test_out_of_fds(void)
{
    // fds 3..31 are free: 14 pipes take 28, the 15th has one fd left.
    int p[15][2];
    for (int i = 0; i < 14; i++)
        CHECK(pipe(p[i]) == 0);
    errno = 0;
    CHECK(pipe(p[14]) == -1 && errno == EMFILE);
    // The failed call left its one free fd free.
    int one[2];
    CHECK(pipe(one) == -1);
    for (int i = 0; i < 14; i++) {
        close(p[i][0]);
        close(p[i][1]);
    }
    errno = 0;
    CHECK(pipe(NULL) == -1 && errno == EFAULT);
    CHECK(pipe(one) == 0 && one[0] == 3 && one[1] == 4);
    close(one[0]);
    close(one[1]);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "broken") == 0) {
        int p[2];
        pipe(p);
        close(p[0]);
        printf("writing to a pipe no one reads...\n");
        write(p[1], "x", 1);
        printf("not reached: the kernel should have ended me\n");
        return 1;
    }
    if (argc == 2 && strcmp(argv[1], "block") == 0) {
        int p[2];
        pipe(p);
        static char fill[4097];
        printf("writing 4097 bytes into a 4096-byte pipe; Ctrl-C to stop\n");
        write(p[1], fill, sizeof fill);
        printf("not reached\n");
        return 1;
    }
    test_read_write();
    test_full_buffer();
    test_stdio();
    test_nonblock();
    test_out_of_fds();
    printf("pipetest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
