/* Shims for the C functions libgit2 calls that the kernel does not export
 * (task 14.24b; declared in compat.h, the list and reasons in README.ace).
 * A git command is one single-threaded process, which makes the
 * seek-based pread/pwrite safe. */
#include <errno.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

/* Read at an offset: seek there, read, seek back. The fd's position is
 * unchanged afterwards, as POSIX says. */
ssize_t pread(int fd, void *buf, size_t n, off_t offset)
{
    off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0 || lseek(fd, offset, SEEK_SET) < 0)
        return -1;
    ssize_t got = read(fd, buf, n);
    int err = errno;
    if (lseek(fd, saved, SEEK_SET) < 0)
        return -1;
    errno = err;
    return got;
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t offset)
{
    off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0 || lseek(fd, offset, SEEK_SET) < 0)
        return -1;
    ssize_t put = write(fd, buf, n);
    int err = errno;
    if (lseek(fd, saved, SEEK_SET) < 0)
        return -1;
    errno = err;
    return put;
}

/* File times: libgit2 sets them only to mark the index or a loose object
 * fresh; its racy-entry checks then compare whole contents instead. The
 * kernel has no call to set a file's times, so these change nothing, but
 * they still fail on a missing file or a bad fd: libgit2's object "freshen"
 * takes utimes' success to mean the object exists, and skips writing it. */
int futimens(int fd, const struct timespec times[2])
{
    struct stat st;
    (void)times;
    return fstat(fd, &st);
}

int utimes(const char *path, const struct timeval times[2])
{
    struct stat st;
    (void)times;
    return stat(path, &st);
}

/* FAT has no hard links. libgit2's local clone tries links first and copies
 * the files when that fails. */
int link(const char *from, const char *to)
{
    (void)from;
    (void)to;
    errno = EPERM;
    return -1;
}

/* One user and no process groups or sessions: libgit2 asks only to seed its
 * random numbers and to compare the real and effective users. */
uid_t getuid(void) { return 0; }
uid_t geteuid(void) { return 0; }
gid_t getgid(void) { return 0; }
pid_t getppid(void) { return 0; }
pid_t getpgid(pid_t pid) { (void)pid; return 0; }
pid_t getsid(pid_t pid) { (void)pid; return 0; }

/* No password database: libgit2 then takes the home directory from $HOME. */
int getpwuid_r(uid_t uid, struct passwd *pwd, char *buf, size_t size, struct passwd **result)
{
    (void)uid;
    (void)pwd;
    (void)buf;
    (void)size;
    *result = NULL;
    return ENOENT;
}

/* assert() (in libgit2's GIT_ASSERT and in PCRE2) expands to this newlib
 * internal, which the kernel does not export: report and stop the program. */
#include <stdio.h>
#include <stdlib.h>

void __assert_func(const char *file, int line, const char *func, const char *expr)
{
    fprintf(stderr, "git: assertion \"%s\" failed: %s:%d (%s)\n", expr, file, line, func ? func : "?");
    abort();
}
