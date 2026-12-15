// fdtest: checks file descriptors and the current directory (tasks 2.2,
// 2.3). Run it from a writable directory (cd /sd, then /sys/tests/fdtest): it
// starts there, makes and removes fdtest.* files, prints one line per
// failed check and a summary. At the end stdout is redirected to
// fdtest.out, so the summary goes to stderr.
// fdtest leave: opens a file and ends without closing it (the kernel
// closes it and logs it).
#define _GNU_SOURCE   // newlib gives <stdlib.h>'s qsort_r the BSD order otherwise
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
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

static void write_file(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK(fd >= 3);
    CHECK(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    CHECK(close(fd) == 0);
}

static void test_std_fds(void)
{
    CHECK(isatty(0) && isatty(1) && isatty(2));
    CHECK(fileno(stdin) == 0 && fileno(stdout) == 1 && fileno(stderr) == 2);
    fflush(stdout);
    const char msg[] = "write(1) reaches the terminal\n";
    CHECK(write(1, msg, sizeof msg - 1) == sizeof msg - 1);
    errno = 0;
    CHECK(lseek(0, 0, SEEK_SET) == -1 && errno == ESPIPE);
}

static void test_open_read_write(void)
{
    write_file("fdtest.tmp", "hello");
    int fd = open("fdtest.tmp", O_RDWR);
    CHECK(fd == 3);   // the lowest free one
    CHECK(lseek(fd, 1, SEEK_SET) == 1);
    char buf[16] = "";
    CHECK(read(fd, buf, sizeof buf) == 4 && memcmp(buf, "ello", 4) == 0);
    CHECK(read(fd, buf, sizeof buf) == 0);
    errno = 0;
    CHECK(isatty(fd) == 0 && errno == ENOTTY);
    CHECK(close(fd) == 0);
    errno = 0;
    CHECK(close(fd) == -1 && errno == EBADF);
    errno = 0;
    CHECK(read(42, buf, 1) == -1 && errno == EBADF);
    errno = 0;
    CHECK(open("no-such-file", O_RDONLY) == -1 && errno == ENOENT);
}

static int cmp_dir(const void *a, const void *b, void *arg)
{
    int d = *(const int *)a - *(const int *)b;
    return *(int *)arg * d;
}

static void test_fsync_realpath(void)
{
    write_file("sync.txt", "data");
    int fd = open("sync.txt", O_RDWR);
    CHECK(fd >= 3);
    CHECK(fsync(fd) == 0);
    CHECK(close(fd) == 0);
    CHECK(fsync(fd) == -1 && errno == EBADF);
    int p[2];
    CHECK(pipe(p) == 0);
    CHECK(fsync(p[1]) == -1 && errno == EINVAL);
    CHECK(close(p[0]) == 0 && close(p[1]) == 0);
    CHECK(fsync(0) == -1 && errno == EINVAL);   // a terminal

    char cwd[256], want[300], got[PATH_MAX];
    CHECK(getcwd(cwd, sizeof cwd) != NULL);
    snprintf(want, sizeof want, "%s/sync.txt", cwd);
    CHECK(realpath("sync.txt", got) == got && strcmp(got, want) == 0);
    CHECK(realpath("./x/../sync.txt", got) == got && strcmp(got, want) == 0);   // folded before the lookup
    CHECK(realpath("../", got) != NULL);   // the parent exists
    CHECK(realpath("no-such-file", got) == NULL && errno == ENOENT);
    char *heap = realpath("sync.txt", NULL);
    CHECK(heap != NULL && strcmp(heap, want) == 0);
    free(heap);
    CHECK(remove("sync.txt") == 0);

    // qsort_r passes its argument to the comparison (GNU order).
    int v[3] = { 3, 1, 2 };
    int dir = -1;
    qsort_r(v, 3, sizeof v[0], cmp_dir, &dir);
    CHECK(v[0] == 3 && v[1] == 2 && v[2] == 1);

    // sscanf is newlib's (14.24b).
    int a = 0, b = 0;
    CHECK(sscanf("12,34", "%d,%d", &a, &b) == 2 && a == 12 && b == 34);
}

static void test_streams(void)
{
    FILE *f = fopen("fdtest.tmp", "a");
    CHECK(f != NULL && fileno(f) == 3);
    CHECK(f != NULL && fputs(" world", f) >= 0 && fclose(f) == 0);

    f = fopen("fdtest.tmp", "r");
    char line[32] = "";
    CHECK(f != NULL && fgets(line, sizeof line, f) != NULL);
    CHECK(strcmp(line, "hello world") == 0);
    CHECK(fclose(f) == 0);

    int fd = open("fdtest.tmp", O_RDONLY);
    f = fdopen(fd, "r");
    CHECK(f != NULL && fileno(f) == fd);
    CHECK(fgetc(f) == 'h');
    CHECK(fclose(f) == 0);
    errno = 0;
    CHECK(close(fd) == -1 && errno == EBADF);   // fclose closed it

    f = fopen("fdtest.tmp", "r");
    f = freopen("fdtest.tmp", "w", f);
    CHECK(f != NULL);
    if (f != NULL) {
        fputs("again", f);
        f = freopen("fdtest.tmp", "r", f);
        CHECK(f != NULL && fgets(line, sizeof line, f) != NULL && strcmp(line, "again") == 0);
        CHECK(f != NULL && fclose(f) == 0);
    }
    errno = 0;
    CHECK(fopen("fdtest.tmp", "rw") == NULL && errno == EINVAL);
}

// The fd table holds 16 (13 beyond stdin, stdout, stderr: EMFILE). Opens
// of one path share one VFS file, so the fd table runs out first.
static void test_fd_limit(void)
{
    int fds[20], count = 0;
    while (count < 20 && (fds[count] = open("/sys/tests/hello.txt", O_RDONLY)) >= 0)
        count++;
    CHECK(count >= 1 && count <= 13 && (errno == EMFILE || errno == ENFILE));
    printf("opened /sys/tests/hello.txt %d times, then: %s\n", count, strerror(errno));
    while (count > 0)
        close(fds[--count]);
}

static void test_cwd(const char *start)
{
    char cwd[256], path[300];
    // "../<start's last name>/fdtest.up" is a file in start, reached upward.
    snprintf(path, sizeof path, "..%s/fdtest.up", strrchr(start, '/'));
    write_file(path, "x");
    CHECK(remove("fdtest.up") == 0);
    CHECK(chdir("..") == 0 && getcwd(cwd, sizeof cwd) != NULL);
    CHECK(strlen(cwd) < strlen(start) && strncmp(start, cwd, strlen(cwd)) == 0);
    CHECK(chdir(start) == 0 && getcwd(cwd, sizeof cwd) && strcmp(cwd, start) == 0);
    CHECK(rename("fdtest.tmp", "fdtest.tm2") == 0 && remove("fdtest.tm2") == 0);
    errno = 0;
    CHECK(chdir("no-such-dir") == -1 && errno == ENOENT);
    write_file("fdtest.tmp", "");
    errno = 0;
    CHECK(chdir("fdtest.tmp") == -1 && errno == ENOTDIR);
    CHECK(remove("fdtest.tmp") == 0);
    errno = 0;
    CHECK(getcwd(cwd, 2) == NULL && errno == ERANGE);
}

static void test_redirect_stdout(void)
{
    CHECK(freopen("fdtest.out", "w", stdout) == stdout);
    CHECK(fileno(stdout) == 1);   // fd 1 was the lowest free one
    printf("redirected\n");
    CHECK(fclose(stdout) == 0);
    char line[32] = "";
    FILE *f = fopen("fdtest.out", "r");
    CHECK(f != NULL && fgets(line, sizeof line, f) && strcmp(line, "redirected\n") == 0);
    if (f != NULL)
        fclose(f);
    CHECK(remove("fdtest.out") == 0);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "leave") == 0) {
        int fd = open("fdtest.left", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        printf("opened fd %d and leaving it open\n", fd);
        return fd >= 0 ? 0 : 1;
    }
    char start[256] = "";
    getcwd(start, sizeof start);
    printf("fdtest in %s\n", start);
    // Its checks write files in the current directory (fopen would give
    // NULL streams to the stream checks).
    int probe = open("fdtest.tmp", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (probe < 0) {
        fprintf(stderr, "fdtest: %s: can't write here: %s\n", start, strerror(errno));
        return 1;
    }
    close(probe);
    test_std_fds();
    test_open_read_write();
    test_fsync_realpath();
    test_streams();
    test_fd_limit();
    test_cwd(start);
    test_redirect_stdout();
    fprintf(stderr, "fdtest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
