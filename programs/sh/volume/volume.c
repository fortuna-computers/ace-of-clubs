// volume: show or set the master volume and the speaker (tasks 11.3d, 11.8a).
//
//   volume [N|+N|-N|speaker [on|off]]
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ace/audio.h>

static int usage(void)
{
    fprintf(stderr, "usage: volume [N|+N|-N|speaker [on|off]]\n");
    return 2;
}

static int fail(void)
{
    fprintf(stderr, "volume: %s\n", strerror(errno));
    return 1;
}

static int speaker(int argc, char **argv)
{
    if (argc > 3)
        return usage();
    if (argc == 2) {
        int on = ace_audio_speaker();
        if (on < 0)
            return fail();
        printf("%s\n", on ? "on" : "off");
        return 0;
    }
    int on;
    if (strcmp(argv[2], "on") == 0)
        on = 1;
    else if (strcmp(argv[2], "off") == 0)
        on = 0;
    else
        return usage();
    return ace_audio_set_speaker(on) < 0 ? fail() : 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "speaker") == 0)
        return speaker(argc, argv);
    if (argc > 2)
        return usage();
    if (argc == 1) {
        int v = ace_audio_volume();
        if (v < 0)
            return fail();
        printf("%d\n", v);
        return 0;
    }
    const char *arg = argv[1];
    const char *digits = (arg[0] == '+' || arg[0] == '-') ? arg + 1 : arg;
    if (digits[0] < '0' || digits[0] > '9')
        return usage();
    char *end;
    errno = 0;
    long n = strtol(digits, &end, 10);
    if (*end != '\0' || errno != 0)
        return usage();
    if (arg[0] == '+' || arg[0] == '-') {
        int cur = ace_audio_volume();
        if (cur < 0)
            return fail();
        n = arg[0] == '+' ? cur + n : cur - n;
        if (n < 0)
            n = 0;
        if (n > 100)
            n = 100;
    }
    if (n > 1000000)   // keep the int cast safe; the kernel rejects it as EINVAL
        n = 1000000;
    if (ace_audio_set_volume((int)n) < 0)
        return fail();
    return 0;
}
