// init: process 1. The kernel starts it at boot; it sets up the first
// environment and runs the shell on the terminal, starting a new one each
// time the shell exits (exit, Ctrl-D). It never ends.
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SHELL       "/rom/sh"
#define PATH        "/rom"
#define HOME        "/sd/home"   // sh runs $HOME/.shrc at start
#define QUICK_EXIT  2   // seconds: a shell ending sooner is failing, not used
#define RETRY_PAUSE 5   // seconds to wait before starting it again then

extern char **environ;

// Start the shell and wait for it. Returns its wait status, or -1 (errno
// set) when it could not start or be waited for.
static int run_shell(void)
{
    char *argv[] = { SHELL, NULL };
    pid_t pid;
    int err = posix_spawn(&pid, SHELL, NULL, NULL, argv, environ);
    if (err != 0) {
        errno = err;
        return -1;
    }
    int status;
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    return status;
}

int main(void)
{
    if (setenv("PATH", PATH, 1) != 0)
        fprintf(stderr, "init: PATH not set: %s\n", strerror(errno));
    if (setenv("HOME", HOME, 1) != 0)
        fprintf(stderr, "init: HOME not set: %s\n", strerror(errno));

    for (;;) {
        time_t start = time(NULL);
        if (run_shell() < 0)
            fprintf(stderr, "init: %s: %s\n", SHELL, strerror(errno));
        if (time(NULL) - start < QUICK_EXIT) {
            fprintf(stderr, "init: %s ended at once; starting it again in %d s\n",
                    SHELL, RETRY_PAUSE);
            sleep(RETRY_PAUSE);
        }
    }
}
