// Host unit tests for the ROM disk's file table (fs_rom_dir.c).
// Run with `make test` in src/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fs_rom_dir.h"

static const uint8_t hello[] = "Hello!";   // 7 bytes, NUL included
static const uint8_t empty[1];

static const fs_rom_file_t files[] = {
    { "README", hello, 3 },
    { "empty", empty, 0 },
    { "hello.txt", hello, sizeof hello },
};
#define COUNT (sizeof files / sizeof files[0])

static void test_root_paths(void)
{
    assert(fs_rom_is_root(""));
    assert(fs_rom_is_root("/"));
    assert(!fs_rom_is_root("/hello.txt"));
    assert(!fs_rom_is_root("//"));
}

static void test_find_by_name(void)
{
    assert(fs_rom_find(files, COUNT, "/hello.txt") == &files[2]);
    assert(fs_rom_find(files, COUNT, "/README") == &files[0]);
}

static void test_find_misses(void)
{
    assert(fs_rom_find(files, COUNT, "/nope") == NULL);
    assert(fs_rom_find(files, COUNT, "/readme") == NULL);       // names are case-sensitive
    assert(fs_rom_find(files, COUNT, "hello.txt") == NULL);     // the VFS always passes a leading /
    assert(fs_rom_find(files, COUNT, "/hello.txt/") == NULL);   // a file is not a directory
    assert(fs_rom_find(files, COUNT, "/x/hello.txt") == NULL);  // no subdirectories
    assert(fs_rom_find(files, COUNT, "/") == NULL);
    assert(fs_rom_find(files, 0, "/hello.txt") == NULL);        // empty disk
}

static void test_read_whole_and_partial(void)
{
    char buf[16];
    memset(buf, 'x', sizeof buf);
    assert(fs_rom_read(&files[2], 0, buf, sizeof buf) == sizeof hello);
    assert(strcmp(buf, "Hello!") == 0);
    assert(fs_rom_read(&files[2], 2, buf, 3) == 3);
    assert(memcmp(buf, "llo", 3) == 0);
}

static void test_read_stops_at_the_end(void)
{
    char buf[16];
    assert(fs_rom_read(&files[2], 5, buf, sizeof buf) == 2);
    assert(fs_rom_read(&files[2], sizeof hello, buf, sizeof buf) == 0);
    assert(fs_rom_read(&files[2], 1000, buf, sizeof buf) == 0);
    assert(fs_rom_read(&files[1], 0, buf, sizeof buf) == 0);    // empty file
    assert(fs_rom_read(&files[2], 0, buf, 0) == 0);
}

static void test_total_size(void)
{
    assert(fs_rom_total_size(files, COUNT) == 3 + 0 + sizeof hello);
    assert(fs_rom_total_size(files, 0) == 0);
}

int main(void)
{
    test_root_paths();
    test_find_by_name();
    test_find_misses();
    test_read_whole_and_partial();
    test_read_stops_at_the_end();
    test_total_size();
    printf("fs rom tests passed\n");
    return 0;
}
