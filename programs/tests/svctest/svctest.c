// svctest: a test service for service.t (task 3.14b).
//
//   svctest run    tick every second, for ever
//   svctest crash  one line, exit 1 at once
//   svctest done   one line, exit 0
//   svctest slow   runs 3 s, exit 1
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";
    if (strcmp(mode, "run") == 0) {
        for (int n = 1;; n++) {
            printf("svctest: tick %d\n", n);
            fflush(stdout);
            sleep(1);
        }
    }
    if (strcmp(mode, "crash") == 0) {
        printf("svctest: crash\n");
        return 1;
    }
    if (strcmp(mode, "done") == 0) {
        printf("svctest: done\n");
        return 0;
    }
    if (strcmp(mode, "slow") == 0) {
        printf("svctest: slow\n");
        fflush(stdout);
        sleep(3);
        return 1;
    }
    fprintf(stderr, "usage: svctest run|crash|done|slow\n");
    return 2;
}
