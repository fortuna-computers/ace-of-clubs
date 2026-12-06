// dltest: checks dlopen, dlsym, dlclose and dlerror (task 5.1) from a plain
// C program. Prints one line per failed check and a summary. The Lua side
// (require of a C module) is /rom/tests/dltest.lua.
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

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

int main(void)
{
    CHECK(dlerror() == NULL);

    CHECK(dlopen("/rom/tests/nothing.so", RTLD_NOW) == NULL);
    CHECK(error_has("/rom/tests/nothing.so: No such file"));
    CHECK(dlopen(NULL, RTLD_NOW) == NULL);
    CHECK(error_has("not supported"));
    CHECK(dlopen("/rom/tests/hello.txt", RTLD_NOW) == NULL);
    CHECK(error_has("not a module"));
    // A Lua module needs the lua program's functions, which this one lacks.
    CHECK(dlopen("/rom/tests/luamod.so", RTLD_NOW) == NULL);
    CHECK(error_has("undefined symbol: lua"));

    // Any ELF file the loader takes can be opened; hello's main is a function.
    void *hello = dlopen("/rom/tests/hello", RTLD_NOW | RTLD_GLOBAL);
    CHECK(hello != NULL);
    CHECK(dlsym(hello, "main") != NULL);
    CHECK(dlsym(hello, "no_such_function") == NULL);
    CHECK(error_has("/rom/tests/hello: undefined symbol: no_such_function"));
    CHECK(dlsym((char *)hello + 1, "main") == NULL);
    CHECK(error_has("not a handle"));

    // The same file again: the same handle, one more use to close.
    CHECK(chdir("/rom/tests") == 0);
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
