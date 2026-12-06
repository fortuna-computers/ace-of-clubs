// leak SECONDS [FILE]: takes memory (PSRAM and internal RAM) and opens FILE
// for writing, never frees or closes them, waits SECONDS and ends. The
// kernel must take it all back; ps shows the memory meanwhile.
// leak free: frees memory it does not own; the kernel ends it (exit 134).
#include <ace.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "free") == 0) {
        free(argv[1]);   // the kernel's copy of the arguments
        printf("still running: the kernel should have ended me\n");
        return 1;
    }
    char *end;
    long seconds = argc >= 2 ? strtol(argv[1], &end, 10) : -1;
    if (argc < 2 || argc > 3 || *end != '\0' || seconds < 0) {
        fprintf(stderr, "usage: leak SECONDS [FILE]   or   leak free\n");
        return 1;
    }
    char *big = malloc(100 * 1024);
    char *fast = ace_malloc_fast(4 * 1024);
    char *copy = strdup("leaked");
    if (big == NULL || fast == NULL || copy == NULL) {
        printf("malloc 100 KB: %p, ace_malloc_fast 4 KB: %p, strdup: %p\n",
               (void *)big, (void *)fast, (void *)copy);
        return 1;
    }
    // Used, so the compiler can't drop the allocations.
    memset(big, 'b', 100 * 1024);
    memset(fast, 'f', 4 * 1024);
    printf("took %c 100 KB, %c 4 KB, %s\n", big[100 * 1024 - 1], fast[4095], copy);
    if (argc == 3) {
        FILE *f = fopen(argv[2], "w");
        if (f == NULL) {
            perror(argv[2]);
            return 1;
        }
        fprintf(f, "written by leak, never closed\n");
        printf("%s open\n", argv[2]);
    }
    sleep(seconds);
    return 0;
}
