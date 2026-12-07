// reboot: shut the system down cleanly and start it again (task 9.1.2; ace_reboot
// in <ace/proc.h>). No confirmation, as on Unix.
//
//   reboot
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace/proc.h>

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: reboot\n");
        return 2;
    }
    ace_reboot();   // returns only on an error
    fprintf(stderr, "reboot: %s\n", strerror(errno));
    return 1;
}
