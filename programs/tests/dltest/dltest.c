// dltest: checks dlopen, dlsym, dlclose and dlerror (task 5.1) from a plain
// C program, and shared libraries (16.58a): dltest needs libdltest.so.1
// and libdltest2.so.1 (which needs libdltest too). Prints one line per
// failed check and a summary. The Lua side (require of a C module) is
// /sys/tests/dltest.lua. `dltest child` (spawned by dltest) checks that its
// process has its own copy of libdltest: exit code 0 if so.
#include <dlfcn.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

int libdltest_length(const char *text);
int libdltest_count(int step);
int libdltest2_count(void);

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);         \
        }                                                                   \
    } while (0)

// Whether dlerror() has a message containing part (and then has none).
static bool error_has(const char *part)
{
    const char *message = dlerror();
    if (message == NULL) {
        fprintf(stderr, "  no dlerror message (wanted \"%s\")\n", part);
        return false;
    }
    if (strstr(message, part) == NULL) {
        fprintf(stderr, "  dlerror: \"%s\" (wanted \"%s\")\n", message, part);
        return false;
    }
    return dlerror() == NULL;
}

// Runs `dltest child` and returns its exit code, or -1.
static int run_child(void)
{
    char *argv[] = { "dltest", "child", NULL };
    pid_t pid;
    if (posix_spawn(&pid, "/sys/tests/dltest", NULL, NULL, argv, environ) != 0)
        return -1;
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void test_libraries(void)
{
    // A library's function calls a kernel function.
    CHECK(libdltest_length("four") == 4);
    // Its global is this process's: the child's copy starts at 0.
    CHECK(libdltest_count(5) == 5);
    CHECK(run_child() == 0);
    CHECK(libdltest_count(0) == 5);
    // A library that needs another shares the process's copy of it.
    CHECK(libdltest2_count() == 5);

    // A module that needs the library uses the program's copy.
    void *mod = dlopen("/sys/tests/dlmod.so", RTLD_NOW);
    CHECK(mod != NULL);
    int (*mod_count)(void) = mod != NULL ? (int (*)(void))dlsym(mod, "dlmod_count") : NULL;
    CHECK(mod_count != NULL && mod_count() == 5);
    CHECK(mod == NULL || dlclose(mod) == 0);
    CHECK(libdltest_count(1) == 6);   // still there after the module went

    // A module that needs a library missing from /sys/lib.
    CHECK(dlopen("/sys/tests/dlmodmissing.so", RTLD_NOW) == NULL);
    CHECK(error_has("libdlmissing.so.1: not found (needed by /sys/tests/dlmodmissing.so)"));
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "child") == 0)
        return libdltest_count(1) == 1 && libdltest2_count() == 1 ? 0 : 1;

    CHECK(dlerror() == NULL);
    test_libraries();

    CHECK(dlopen("/sys/tests/nothing.so", RTLD_NOW) == NULL);
    CHECK(error_has("/sys/tests/nothing.so: No such file"));
    CHECK(dlopen(NULL, RTLD_NOW) == NULL);
    CHECK(error_has("not supported"));
    CHECK(dlopen("/sys/tests/hello.txt", RTLD_NOW) == NULL);
    CHECK(error_has("not a module"));
    // A Lua module needs the lua program's functions, which this one lacks.
    CHECK(dlopen("/sys/tests/luamod.so", RTLD_NOW) == NULL);
    CHECK(error_has("undefined symbol: lua"));

    // Any ELF file the loader takes can be opened; hello's main is a function.
    void *hello = dlopen("/sys/tests/hello", RTLD_NOW | RTLD_GLOBAL);
    CHECK(hello != NULL);
    CHECK(dlsym(hello, "main") != NULL);
    CHECK(dlsym(hello, "no_such_function") == NULL);
    CHECK(error_has("/sys/tests/hello: undefined symbol: no_such_function"));
    CHECK(dlsym((char *)hello + 1, "main") == NULL);
    CHECK(error_has("not a handle"));

    // The same file again: the same handle, one more use to close.
    CHECK(chdir("/sys/tests") == 0);
    void *again = dlopen("hello", RTLD_LAZY);
    CHECK(again == hello);
    CHECK(dlclose(again) == 0);
    CHECK(dlsym(hello, "main") != NULL);
    CHECK(dlclose(hello) == 0);
    CHECK(dlclose(hello) == -1);
    CHECK(error_has("not a handle"));

    // Left open: the kernel frees it when the process ends.
    CHECK(dlopen("hello", RTLD_NOW) != NULL);

    printf("dltest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
