// Host unit tests for open files: the core (holders, dispatch), the VFS
// kind, the directory kind and the memory kind, on the host's own files. Run with `make test` in kernel/.
#define _POSIX_C_SOURCE 200809L   // mkstemp, fcntl
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "file_own.h"

static char path[] = "/tmp/test_file_XXXXXX";

static bool fd_open(int fd)
{
    return fcntl(fd, F_GETFD) != -1;
}

static void test_write_seek_read(void)
{
    file_t *f;
    assert(file_open_path(path, O_RDWR | O_TRUNC, 0, &f) == 0);
    assert(!file_is_tty(f));
    assert(file_write(f, "hello", 5) == 5);
    assert(file_lseek(f, 1, SEEK_SET) == 1);
    char buf[8] = "";
    assert(file_read(f, buf, sizeof buf) == 4);
    assert(memcmp(buf, "ello", 4) == 0);
    assert(file_read(f, buf, sizeof buf) == 0);   // end of file
    assert(file_close(f) == 0);
}

static void test_open_errors(void)
{
    file_t *f = NULL;
    assert(file_open_path("/nonexistent/dir/x", O_RDONLY, 0, &f) == -ENOENT);
    assert(f == NULL);
}

static void test_read_on_write_only_fails(void)
{
    file_t *f;
    assert(file_open_path(path, O_WRONLY, 0, &f) == 0);
    char c;
    assert(file_read(f, &c, 1) == -EBADF);
    assert(file_close(f) == 0);
}

static void test_last_holder_closes(void)
{
    file_t *f;
    assert(file_open_path(path, O_RDONLY, 0, &f) == 0);
    int fd = file_vfs_fd(f);
    assert(file_ref(f) == f);
    assert(file_close(f) == 0);
    assert(fd_open(fd));            // one holder left
    assert(file_lseek(f, 0, SEEK_END) == 5);
    assert(file_close(f) == 0);
    assert(!fd_open(fd));
}

// A kind whose close fails, to see the error come back.
static int failing_close(file_t *f)
{
    (void)f;
    return -EIO;
}

static void test_close_error_returned(void)
{
    static const file_ops_t ops = { .close = failing_close };
    file_t *f = file_new(&ops);
    assert(f != NULL);
    assert(file_close(f) == -EIO);
}

static void test_directory(void)
{
    file_t *f;
    assert(file_open_dir("/tmp", &f) == 0);
    assert(strcmp(file_dir_path(f), "/tmp") == 0);
    assert(!file_is_tty(f));
    char c;
    assert(file_read(f, &c, 1) == -EISDIR);
    assert(file_write(f, "x", 1) == -EBADF);
    assert(file_lseek(f, 0, SEEK_SET) == -ESPIPE);
    assert(file_close(f) == 0);

    assert(file_open_dir(path, &f) == -ENOTDIR);         // a plain file
    assert(file_open_dir("/nonexistent/dir", &f) == -ENOENT);

    assert(file_open_path(path, O_RDONLY, 0, &f) == 0);
    assert(file_dir_path(f) == NULL);                    // not a directory
    assert(file_close(f) == 0);
}

static void test_stat(void)
{
    file_t *f;
    struct stat st;
    assert(file_open_path(path, O_RDWR | O_TRUNC, 0, &f) == 0);
    assert(file_write(f, "abc", 3) == 3);
    assert(file_stat(f, &st) == 0);
    assert(S_ISREG(st.st_mode) && st.st_size == 3);
    assert(file_close(f) == 0);
    assert(file_open_dir("/tmp", &f) == 0);
    assert(file_stat(f, &st) == 0 && S_ISDIR(st.st_mode));
    assert(file_close(f) == 0);
}

static void test_memory(void)
{
    char text[] = "one\ntwo";
    file_t *f;
    assert(file_open_mem(text, sizeof text - 1, &f) == 0);
    text[0] = 'X';                                       // a copy: not seen
    char buf[16] = "";
    assert(file_read(f, buf, 4) == 4 && memcmp(buf, "one\n", 4) == 0);
    assert(file_read(f, buf, sizeof buf) == 3 && memcmp(buf, "two", 3) == 0);
    assert(file_read(f, buf, sizeof buf) == 0);          // end of file
    assert(file_write(f, "x", 1) == -EBADF);
    assert(file_lseek(f, 1, SEEK_SET) == 1);
    assert(file_read(f, buf, 2) == 2 && memcmp(buf, "ne", 2) == 0);
    assert(file_lseek(f, -1, SEEK_END) == 6);
    assert(file_lseek(f, 1, SEEK_END) == -EINVAL);       // past the end
    assert(file_lseek(f, -8, SEEK_CUR) == -EINVAL);      // before the start
    assert(file_lseek(f, 0, 99) == -EINVAL);
    struct stat st;
    assert(file_stat(f, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 7);
    assert(!file_is_tty(f) && file_dir_path(f) == NULL);
    assert(file_close(f) == 0);

    assert(file_open_mem("", 0, &f) == 0);               // empty: at once EOF
    assert(file_read(f, buf, sizeof buf) == 0);
    assert(file_close(f) == 0);
}

static void test_memory_empty(void)
{
    file_t *f;
    assert(file_open_mem("", 0, &f) == 0);
    char buf[4];
    assert(file_read(f, buf, sizeof buf) == 0);
    assert(file_truncate(f, 0) == -EINVAL);   // read-only
    assert(file_close(f) == 0);
}

static void test_tmp(void)
{
    file_t *f;
    assert(file_open_tmp(&f) == 0);
    struct stat st;
    assert(file_stat(f, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0);
    char buf[3000];
    assert(file_read(f, buf, sizeof buf) == 0);            // empty
    assert(file_write(f, "hello", 5) == 5);
    assert(file_lseek(f, 0, SEEK_SET) == 0);
    assert(file_read(f, buf, sizeof buf) == 5 && memcmp(buf, "hello", 5) == 0);
    assert(file_lseek(f, 1, SEEK_SET) == 1);
    assert(file_write(f, "E", 1) == 1);                    // overwrite in place
    // Past the end: the gap reads as zeros. Crosses the first 1 KB buffer.
    assert(file_lseek(f, 2000, SEEK_SET) == 2000);
    assert(file_write(f, "!", 1) == 1);
    assert(file_stat(f, &st) == 0 && st.st_size == 2001);
    assert(file_lseek(f, 0, SEEK_SET) == 0);
    assert(file_read(f, buf, sizeof buf) == 2001);
    assert(memcmp(buf, "hEllo", 5) == 0 && buf[5] == 0 && buf[1999] == 0 && buf[2000] == '!');
    assert(file_truncate(f, 2) == 0);
    assert(file_lseek(f, 0, SEEK_END) == 2);
    assert(file_truncate(f, 4) == 0);                      // extended with zeros
    assert(file_lseek(f, 0, SEEK_SET) == 0);
    assert(file_read(f, buf, sizeof buf) == 4 && memcmp(buf, "hE\0\0", 4) == 0);
    assert(file_truncate(f, -1) == -EINVAL);
    assert(file_lseek(f, -1, SEEK_SET) == -EINVAL);
    assert(!file_is_tty(f));
    assert(file_close(f) == 0);
}

// Writes stop at FILE_TMP_MAX: what fits goes in, then EFBIG.
static void test_tmp_limit(void)
{
    file_t *f;
    assert(file_open_tmp(&f) == 0);
    assert(file_lseek(f, FILE_TMP_MAX - 2, SEEK_SET) == FILE_TMP_MAX - 2);
    assert(file_write(f, "abcd", 4) == 2);
    assert(file_write(f, "x", 1) == -EFBIG);
    assert(file_write(f, "", 0) == 0);
    struct stat st;
    assert(file_stat(f, &st) == 0 && st.st_size == FILE_TMP_MAX);
    assert(file_lseek(f, FILE_TMP_MAX + 10, SEEK_SET) == FILE_TMP_MAX + 10);
    assert(file_write(f, "x", 1) == -EFBIG);
    assert(file_truncate(f, FILE_TMP_MAX + 1) == -EFBIG);
    assert(file_close(f) == 0);
}

// Kinds that never wait are always ready, and file_poll gives only
// what was asked (POLLRDNORM and POLLWRNORM along with POLLIN, POLLOUT).
static void test_poll_always_ready(void)
{
    file_t *f;
    assert(file_open_mem("abc", 3, &f) == 0);
    assert(file_poll(f, POLLIN | POLLOUT) == (POLLIN | POLLOUT));
    assert(file_poll(f, POLLIN) == POLLIN);
    assert(file_poll(f, POLLIN | POLLRDNORM) == (POLLIN | POLLRDNORM));
    assert(file_poll(f, POLLPRI) == 0);
    assert(file_close(f) == 0);
    assert(file_open_path(path, O_RDONLY, 0, &f) == 0);
    assert(file_poll(f, POLLOUT) == POLLOUT);
    assert(file_close(f) == 0);
}


// A reader opened while a writer has the file sees each write at once, at
// its own position; both share one fd (FatFs allows one open per file).
static void test_reader_follows_writer(void)
{
    file_t *w, *r;
    assert(file_open_path(path, O_WRONLY | O_TRUNC, 0, &w) == 0);
    assert(file_write(w, "ab", 2) == 2);
    assert(file_open_path(path, O_RDONLY, 0, &r) == 0);
    assert(file_vfs_fd(r) == file_vfs_fd(w));
    char buf[8];
    assert(file_read(r, buf, sizeof buf) == 2 && memcmp(buf, "ab", 2) == 0);
    assert(file_read(r, buf, sizeof buf) == 0);
    assert(file_write(w, "cd", 2) == 2);
    assert(file_read(r, buf, sizeof buf) == 2 && memcmp(buf, "cd", 2) == 0);
    assert(file_lseek(w, 0, SEEK_CUR) == 4);
    assert(file_lseek(r, 1, SEEK_SET) == 1);
    assert(file_write(w, "e", 1) == 1);   // the writer's position is its own
    assert(file_read(r, buf, sizeof buf) == 4 && memcmp(buf, "bcde", 4) == 0);
    int fd = file_vfs_fd(r);
    assert(file_close(w) == 0);
    assert(fd_open(fd));
    assert(file_close(r) == 0);
    assert(!fd_open(fd));
}

// SEEK_END computes from the size: a negative offset before the start is
// EINVAL and the file keeps its size; a read past the end of a shared
// writable file returns 0.
static void test_seek_end_and_eof(void)
{
    file_t *f;
    assert(file_open_path(path, O_RDWR | O_TRUNC, 0, &f) == 0);
    assert(file_write(f, "abc", 3) == 3);
    assert(file_lseek(f, -1, SEEK_END) == 2);
    assert(file_lseek(f, -4, SEEK_END) == -EINVAL);
    assert(file_lseek(f, 0, SEEK_END) == 3);
    assert(file_lseek(f, 10, SEEK_SET) == 10);
    char buf[4];
    assert(file_read(f, buf, sizeof buf) == 0);
    assert(file_lseek(f, 0, SEEK_END) == 3);
    assert(file_close(f) == 0);
}

// The reader first: the writer's open reopens the shared fd read-write,
// and the reader keeps its place.
static void test_writer_joins_reader(void)
{
    file_t *w, *r, *w2;
    assert(file_open_path(path, O_WRONLY | O_TRUNC, 0, &w) == 0);
    assert(file_write(w, "xyz", 3) == 3);
    assert(file_close(w) == 0);
    assert(file_open_path(path, O_RDONLY, 0, &r) == 0);
    char buf[8];
    assert(file_read(r, buf, 1) == 1 && buf[0] == 'x');
    assert(file_open_path(path, O_WRONLY | O_APPEND, 0, &w) == 0);
    assert(file_write(w, "!", 1) == 1);
    assert(file_read(r, buf, sizeof buf) == 3 && memcmp(buf, "yz!", 3) == 0);
    assert(file_open_path(path, O_RDWR, 0, &w2) == -EACCES);   // one writer
    assert(file_write(r, "q", 1) == -EBADF);
    assert(file_truncate(r, 0) == -EINVAL);
    assert(file_open_path(path, O_RDONLY | O_CREAT | O_EXCL, 0600, &w2) == -EEXIST);
    assert(file_close(w) == 0);
    assert(file_open_path(path, O_RDWR, 0, &w2) == 0);   // the writer left
    assert(file_close(w2) == 0);
    assert(file_close(r) == 0);
}

// A forced unmount detaches the files under a prefix: the fd is closed, the
// holders get EIO, close still works, and a new open starts a fresh node.
static void test_detach(void)
{
    file_t *w, *r, *other;
    assert(file_open_path(path, O_RDWR | O_TRUNC, 0, &w) == 0);
    assert(file_write(w, "abc", 3) == 3);
    assert(file_open_path(path, O_RDONLY, 0, &r) == 0);
    int fd = file_vfs_fd(w);
    assert(file_vfs_detach("/nonexistent") == 0);
    char prefix[64];
    strcpy(prefix, path);
    *strrchr(prefix, '/') = '\0';   // the directory holding the file
    assert(file_vfs_detach(prefix) >= 1);
    assert(!fd_open(fd));
    char buf[4];
    assert(file_read(r, buf, sizeof buf) == -EIO);
    assert(file_write(w, "x", 1) == -EIO);
    struct stat st;
    assert(file_stat(r, &st) == -EIO);
    assert(file_open_path(path, O_RDONLY, 0, &other) == 0);
    assert(file_vfs_fd(other) != -1);
    assert(file_read(other, buf, sizeof buf) == 3);
    assert(file_close(w) == 0);
    assert(file_close(r) == 0);
    assert(file_close(other) == 0);
}

int main(void)
{
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    test_write_seek_read();
    test_open_errors();
    test_read_on_write_only_fails();
    test_last_holder_closes();
    test_close_error_returned();
    test_directory();
    test_stat();
    test_memory();
    test_memory_empty();
    test_tmp();
    test_tmp_limit();
    test_poll_always_ready();
    test_reader_follows_writer();
    test_seek_end_and_eof();
    test_writer_joins_reader();
    test_detach();
    unlink(path);
    puts("file tests passed");
    return 0;
}
