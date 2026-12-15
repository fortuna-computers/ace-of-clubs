// init's services, the process work (see init_service.h): start a service's
// program with its log file, end it, the clock.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "init_service.h"

#define LOG_DIR      "/sd/var/log"
#define LOG_MAX      (64 * 1024)   // a log over this is moved to NAME.log.1 at a start
#define ARGS_MAX     16

extern char **environ;

time_t svc_now(void)
{
    return time(NULL);
}

static bool make_dir(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

// The service's log file, opened for appending (rotated first when too big),
// or -1: the service then writes to init's own stdout and stderr. A failure
// is logged once, until a log opens again.
static int open_log(const char *name)
{
    static bool failed_last;
    char path[64], old[68];
    snprintf(path, sizeof path, LOG_DIR "/%s.log", name);
    int fd = -1;
    if (make_dir("/sd/var") && make_dir(LOG_DIR)) {
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size > LOG_MAX) {
            snprintf(old, sizeof old, "%s.1", path);
            if (rename(path, old) != 0)
                fprintf(stderr, "init: rename %s: %s\n", path, strerror(errno));
        }
        fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    }
    if (fd < 0) {
        if (!failed_last)
            fprintf(stderr, "init: service log %s: %s; services write to the serial terminal\n",
                    path, strerror(errno));
        failed_last = true;
        return -1;
    }
    failed_last = false;
    return fd;
}

pid_t svc_spawn(const char *name, const char *command)
{
    char line[SERVICE_CMD_MAX + 1], *argv[ARGS_MAX + 1];
    snprintf(line, sizeof line, "%s", command);
    int argc = 0;
    // Words split by hand: the kernel exports no strtok_r.
    for (char *p = line + strspn(line, " \t"); *p != '\0'; p += strspn(p, " \t")) {
        if (argc == ARGS_MAX) {
            errno = E2BIG;
            return -1;
        }
        argv[argc++] = p;
        p += strcspn(p, " \t");
        if (*p != '\0')
            *p++ = '\0';
    }
    argv[argc] = NULL;
    if (argc == 0) {
        errno = EINVAL;
        return -1;
    }

    // stdin: the read end of a pipe nobody writes to, so a read gets EOF.
    int in[2];
    if (pipe(in) != 0)
        return -1;
    int log = open_log(name);
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t attr;
    pid_t pid = -1;
    int err = posix_spawn_file_actions_init(&fa);
    if (err == 0) {
        err = posix_spawnattr_init(&attr);
        if (err != 0)
            posix_spawn_file_actions_destroy(&fa);
    }
    if (err == 0) {
        posix_spawn_file_actions_adddup2(&fa, in[0], 0);
        if (log >= 0) {
            posix_spawn_file_actions_adddup2(&fa, log, 1);
            posix_spawn_file_actions_adddup2(&fa, log, 2);
        }
        // Its own process group: a Ctrl-C on the terminal doesn't reach it.
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attr, 0);

        // A child starts in its parent's directory: / for services.
        char cwd[256];
        bool have_cwd = getcwd(cwd, sizeof cwd) != NULL;
        if (chdir("/") != 0)
            fprintf(stderr, "init: chdir /: %s\n", strerror(errno));
        err = posix_spawn(&pid, argv[0], &fa, &attr, argv, environ);
        if (have_cwd && chdir(cwd) != 0)
            fprintf(stderr, "init: chdir %s: %s\n", cwd, strerror(errno));
        posix_spawnattr_destroy(&attr);
        posix_spawn_file_actions_destroy(&fa);
    }
    close(in[0]);
    close(in[1]);
    if (log >= 0)
        close(log);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return pid;
}

int svc_terminate(pid_t pid)
{
    if (kill(pid, SIGTERM) != 0 && errno != ESRCH)
        fprintf(stderr, "init: kill %d: %s\n", (int)pid, strerror(errno));
    int st;
    if (waitpid(pid, &st, 0) != pid) {
        fprintf(stderr, "init: waitpid %d: %s\n", (int)pid, strerror(errno));
        return -1;
    }
    return WEXITSTATUS(st);
}
