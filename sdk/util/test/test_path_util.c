#include "path_util.h"

#include <stdio.h>
#include <string.h>

static int failed;
#define BASE(in, want) do { if (strcmp(path_base(in), want) != 0) { \
    printf("FAIL line %d: path_base(\"%s\") = \"%s\", want \"%s\"\n", __LINE__, in, path_base(in), want); failed++; } } while (0)

int main(void)
{
    BASE("/a/b", "b");
    BASE("b", "b");
    BASE("/a/b/", "/a/b/");
    BASE("/", "/");
    BASE("", "");
    BASE("/a", "a");
    BASE("a/b.txt", "b.txt");
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
