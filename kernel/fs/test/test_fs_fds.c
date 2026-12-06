// Host unit tests for reading open fds from esp_vfs_dump_fds() text (fs_fds.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>

#include "fs_fds.h"

// The header and line format of ESP-IDF's esp_vfs_dump_fds().
static const char dump[] =
    "------------------------------------------------------\n"
    "<VFS Path Prefix>-<FD seen by App>-<FD seen by driver>\n"
    "------------------------------------------------------\n"
    "(/dev/uart/0) - 0x0 - 0x0\n"
    "(/sd) - 0x3 - 0x0\n"
    "(/sd2) - 0x4 - 0x0\n"
    "(socket) - 0x3e - 0x0\n"
    "(/sd) - 0x1f - 0x1\n";

static void test_finds_the_fds_of_one_prefix(void)
{
    int fds[4];
    assert(fs_fds_find(dump, "/sd", fds, 4) == 2);
    assert(fds[0] == 3 && fds[1] == 0x1f);
    assert(fs_fds_find(dump, "/sd2", fds, 4) == 1);
    assert(fds[0] == 4);
}

static void test_prefix_matches_whole(void)
{
    int fds[4];
    assert(fs_fds_find(dump, "/s", fds, 4) == 0);
    assert(fs_fds_find(dump, "/sd3", fds, 4) == 0);
}

static void test_counts_past_max(void)
{
    int fds[1] = { -1 };
    assert(fs_fds_find(dump, "/sd", fds, 1) == 2);
    assert(fds[0] == 3);
    assert(fs_fds_find(dump, "/sd", NULL, 0) == 2);
}

static void test_empty_and_unterminated(void)
{
    int fds[2];
    assert(fs_fds_find("", "/sd", fds, 2) == 0);
    assert(fs_fds_find("(/sd) - 0x5 - 0x2", "/sd", fds, 2) == 1);   // no final newline
    assert(fds[0] == 5);
}

int main(void)
{
    test_finds_the_fds_of_one_prefix();
    test_prefix_matches_whole();
    test_counts_past_max();
    test_empty_and_unterminated();
    printf("fs fds: all tests passed\n");
    return 0;
}
