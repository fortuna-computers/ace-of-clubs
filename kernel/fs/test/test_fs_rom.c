// Host unit tests for the ROM disk's file table (fs_rom_dir.c).
// Run with `make test` in kernel/.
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
    { "test/a", hello, 3 },
    { "test/b", empty, 0 },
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
    assert(fs_rom_find(files, COUNT, "/x/hello.txt") == NULL);
    assert(fs_rom_find(files, COUNT, "/test") == NULL);         // a directory is not a file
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
    assert(fs_rom_total_size(files, COUNT) == 3 + 0 + sizeof hello + 3 + 0);
    assert(fs_rom_total_size(files, 0) == 0);
}

static void test_find_in_directory(void)
{
    assert(fs_rom_find(files, COUNT, "/test/a") == &files[3]);
    assert(fs_rom_find(files, COUNT, "/test/c") == NULL);
}

static void test_is_dir(void)
{
    assert(fs_rom_is_dir(files, COUNT, "/test"));
    assert(!fs_rom_is_dir(files, COUNT, "/tes"));        // a prefix of a name is not a directory
    assert(!fs_rom_is_dir(files, COUNT, "/hello.txt"));
    assert(!fs_rom_is_dir(files, COUNT, "/"));           // the root has its own test
    assert(!fs_rom_is_dir(files, COUNT, ""));
    assert(!fs_rom_is_dir(files, 0, "/test"));
}

static void list(const char *dir, const char *expected)
{
    char out[128] = "";
    char name[FS_ROM_NAME_MAX + 1];
    const fs_rom_file_t *f;
    size_t cursor = 0;
    while (fs_rom_dir_next(files, COUNT, dir, &cursor, name, &f)) {
        strcat(out, name);
        strcat(out, f ? " " : "/ ");
    }
    assert(strcmp(out, expected) == 0);
}

static void test_listing(void)
{
    list("", "README empty hello.txt test/ ");   // the subdirectory once, not per file
    list("/", "README empty hello.txt test/ ");
    list("/test", "a b ");
    list("/nope", "");
    list("/hello.txt", "");
}

// Two levels, as /sys/lualib/socket/ (LuaSocket's layout, task 8.13).
static const fs_rom_file_t deep[] = {
    { "lualib/ace.so", hello, 3 },
    { "lualib/socket.lua", hello, 3 },
    { "lualib/socket/core.so", hello, 3 },
    { "lualib/socket/http.lua", hello, 3 },
    { "lualib/mime/core.so", hello, 3 },
    { "lualib/mime.lua", hello, 3 },
};
#define DEEP_COUNT (sizeof deep / sizeof deep[0])

static void list_deep(const char *dir, const char *expected)
{
    char out[128] = "";
    char name[FS_ROM_NAME_MAX + 1];
    const fs_rom_file_t *f;
    size_t cursor = 0;
    while (fs_rom_dir_next(deep, DEEP_COUNT, dir, &cursor, name, &f)) {
        strcat(out, name);
        strcat(out, f ? " " : "/ ");
    }
    assert(strcmp(out, expected) == 0);
}

static void test_two_levels(void)
{
    list_deep("", "lualib/ ");
    list_deep("/lualib", "ace.so socket.lua socket/ mime/ mime.lua ");   // each subdirectory once
    list_deep("/lualib/socket", "core.so http.lua ");
    list_deep("/lualib/mime", "core.so ");
    list_deep("/lualib/soc", "");                        // a prefix is not a directory
    list_deep("/lualib/socket.lua", "");
    assert(fs_rom_is_dir(deep, DEEP_COUNT, "/lualib/socket"));
    assert(!fs_rom_is_dir(deep, DEEP_COUNT, "/lualib/socket.lua"));
    assert(fs_rom_find(deep, DEEP_COUNT, "/lualib/socket/core.so") == &deep[2]);
    assert(fs_rom_find(deep, DEEP_COUNT, "/lualib/socket") == NULL);
}

int main(void)
{
    test_two_levels();
    test_find_in_directory();
    test_is_dir();
    test_listing();
    test_root_paths();
    test_find_by_name();
    test_find_misses();
    test_read_whole_and_partial();
    test_read_stops_at_the_end();
    test_total_size();
    printf("fs rom tests passed\n");
    return 0;
}
