// Host unit tests for the fd table and fopen modes. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>

#include "proc_fd.h"

// Distinct non-NULL pointers stand in for open files.
static char a, b, c;
#define FA ((file_t *)&a)
#define FB ((file_t *)&b)
#define FC ((file_t *)&c)

static void test_lowest_free_fd(void)
{
    file_t *fds[PROC_FILES_MAX] = { 0 };
    assert(proc_fd_add(fds, FA) == 0);
    assert(proc_fd_add(fds, FB) == 1);
    assert(proc_fd_take(fds, 0) == FA);
    assert(proc_fd_add(fds, FC) == 0);   // the freed one first
    assert(proc_fd_get(fds, 0) == FC);
    assert(proc_fd_get(fds, 1) == FB);
}

static void test_table_full(void)
{
    file_t *fds[PROC_FILES_MAX] = { 0 };
    for (int i = 0; i < PROC_FILES_MAX; i++)
        assert(proc_fd_add(fds, FA) == i);
    assert(proc_fd_add(fds, FB) == -EMFILE);
}

static void test_add_from(void)
{
    file_t *fds[PROC_FILES_MAX] = { 0 };
    assert(proc_fd_add(fds, FA) == 0);
    assert(proc_fd_add_from(fds, FB, 3) == 3);
    assert(proc_fd_add_from(fds, FC, 3) == 4);   // 3 taken: the next one
    assert(proc_fd_add_from(fds, FC, 0) == 1);   // lowest free at or above 0
    assert(proc_fd_add_from(fds, FA, PROC_FILES_MAX - 1) == PROC_FILES_MAX - 1);
    assert(proc_fd_add_from(fds, FA, PROC_FILES_MAX - 1) == -EMFILE);
    assert(proc_fd_add_from(fds, FA, -1) == -EINVAL);
    assert(proc_fd_add_from(fds, FA, PROC_FILES_MAX) == -EINVAL);
}

static void test_bad_fds(void)
{
    file_t *fds[PROC_FILES_MAX] = { 0 };
    assert(proc_fd_get(fds, 0) == NULL);         // not open
    assert(proc_fd_get(fds, -1) == NULL);
    assert(proc_fd_get(fds, PROC_FILES_MAX) == NULL);
    assert(proc_fd_take(fds, 3) == NULL);
    assert(proc_fd_take(fds, -5) == NULL);
}

static int flags_of(const char *mode)
{
    int flags = -1;
    assert(proc_fd_mode_flags(mode, &flags));
    return flags;
}

static void test_modes(void)
{
    assert(flags_of("r") == O_RDONLY);
    assert(flags_of("rb") == O_RDONLY);
    assert(flags_of("r+") == O_RDWR);
    assert(flags_of("rb+") == O_RDWR);
    assert(flags_of("w") == (O_WRONLY | O_CREAT | O_TRUNC));
    assert(flags_of("w+b") == (O_RDWR | O_CREAT | O_TRUNC));
    assert(flags_of("wx") == (O_WRONLY | O_CREAT | O_TRUNC | O_EXCL));
    assert(flags_of("a") == (O_WRONLY | O_CREAT | O_APPEND));
    assert(flags_of("a+") == (O_RDWR | O_CREAT | O_APPEND));
}

static void test_bad_modes(void)
{
    int flags;
    assert(!proc_fd_mode_flags("", &flags));
    assert(!proc_fd_mode_flags("x", &flags));
    assert(!proc_fd_mode_flags("rw", &flags));
    assert(!proc_fd_mode_flags("rx", &flags));   // x only with w
    assert(!proc_fd_mode_flags(NULL, &flags));
}

int main(void)
{
    test_lowest_free_fd();
    test_table_full();
    test_add_from();
    test_bad_fds();
    test_modes();
    test_bad_modes();
    puts("proc_fd tests passed");
    return 0;
}
