// count N: prints 1 to N, one a second. Long enough to run in the
// background, show up in ps and be killed.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int count_main(int argc, char **argv)
{
    char *end;
    long n = argc == 2 ? strtol(argv[1], &end, 10) : 0;
    if (argc != 2 || *end != '\0' || n < 1) {
        fprintf(stderr, "usage: count N   (N a whole number, 1 or more)\n");
        return 1;
    }
    for (long i = 1; i <= n; i++) {
        printf("%ld\n", i);
        if (i < n)
            sleep(1);
    }
    return 0;
}
