// halt: shut the system down cleanly and leave it safe to power off (task 9.1.2; ace_halt
// in <ace/proc.h>). No confirmation, as on Unix.
//
//   halt
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace/proc.h>

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: halt\n");
        return 2;
    }
    ace_halt();   // returns only on an error
    fprintf(stderr, "halt: %s\n", strerror(errno));
    return 1;
}
