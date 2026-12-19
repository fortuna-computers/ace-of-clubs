// libdltest.so.1: the shared library dltest checks the loader's shared
// libraries with (16.58a). Each process that loads it has its own copy, so
// its own counter.
#include <string.h>

static int count;

// Calls a kernel function, so the library's own names are resolved too.
int libdltest_length(const char *text)
{
    return (int)strlen(text);
}

// The counter after adding step to it.
int libdltest_count(int step)
{
    count += step;
    return count;
}
