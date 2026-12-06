// Host unit tests for path resolution. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "path.h"

#define CHECK_STR(actual, expected) do {                                     \
        const char *a_ = (actual), *e_ = (expected);                         \
        if (strcmp(a_, e_) != 0) {                                           \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n",          \
                    __FILE__, __LINE__, a_, e_);                             \
            assert(0);                                                       \
        }                                                                    \
    } while (0)

static void check_resolve(const char *cwd, const char *path, const char *expected)
{
    char out[PATH_SIZE];
    assert(path_resolve(cwd, path, out, sizeof out));
    CHECK_STR(out, expected);
}

static void test_path_absolute(void)
{
    check_resolve("/sd", "/sd2/games", "/sd2/games");
    check_resolve("/sd", "/", "/");
}

static void test_path_relative(void)
{
    check_resolve("/sd", "games", "/sd/games");
    check_resolve("/", "sd", "/sd");
    check_resolve("/sd/games", "", "/sd/games");
}

static void test_path_dots(void)
{
    check_resolve("/sd/games", "..", "/sd");
    check_resolve("/sd/games", "../docs/./a.txt", "/sd/docs/a.txt");
    check_resolve("/sd", "../..", "/");
    check_resolve("/", "..", "/");
    check_resolve("/sd", ".", "/sd");
    check_resolve("/sd", "...", "/sd/...");   // a name, not a parent
}

static void test_path_slashes(void)
{
    check_resolve("/", "//sd///games/", "/sd/games");
    check_resolve("/sd/", "games//", "/sd/games");
}

static void test_path_too_long(void)
{
    char out[8];
    assert(path_resolve("/", "/sd/abc", out, sizeof out));    // 7 chars + NUL
    CHECK_STR(out, "/sd/abc");
    assert(!path_resolve("/", "/sd/abcd", out, sizeof out));
    assert(path_resolve("/", "/sd/abcd/..", out, sizeof out) == false);
}

int main(void)
{
    test_path_absolute();
    test_path_relative();
    test_path_dots();
    test_path_slashes();
    test_path_too_long();
    puts("path tests passed");
    return 0;
}
