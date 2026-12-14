// beep: play the system beep (task 11.3a; ace_beep in <ace/audio.h>).
//
//   beep
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace/audio.h>

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: beep\n");
        return 2;
    }
    if (ace_beep() < 0) {
        fprintf(stderr, "beep: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}
