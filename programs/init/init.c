// init: process 1. The kernel starts it at boot; it sets up the first
// environment, runs the shell on the terminal, starting a new one each time
// it exits (exit, Ctrl-D), and, when [init] session in system.conf is wm (the
// default), the window manager beside it. It also supervises the services
// of system.conf's [services] (init_service.c), starts those in
// init.services after sh and wm, and answers the service manager's requests
// on the queue /init (init_ctl.c). It never ends.
#include <ace/config.h>
#include <ace/fs.h>
#include <errno.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <size_util.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "init_ctl.h"
#include "init_service.h"

#define SHELL       "/sys/sh/sh"
#define WM          "/sys/wm/wm"
#define PATH        "/sys/sh:/sys/wm:/sd/bin"
#define HOME        "/sd/home"   // sh runs $HOME/.shrc at start
#define QUICK_EXIT  2   // seconds: a shell ending sooner is failing, not used
#define RETRY_PAUSE 5   // seconds to wait before starting it again then
#define WM_TRIES    2   // quick window manager endings in a row before giving up
#define POLL_MS     100 // how often init looks at its children

extern char **environ;

// Start a program with init's environment. Returns its pid, or -1 (errno set).
static pid_t start(const char *path, char *const argv[])
{
    pid_t pid;
    int err = posix_spawn(&pid, path, NULL, NULL, argv, environ);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return pid;
}

// A program init keeps running: the pid, when it started, and, for the one
// that may be given up, how many times in a row it ended at once.
struct job {
    const char *path;
    char *const *argv;
    pid_t pid;          // 0: not running
    time_t started;
    time_t restart_at;  // when to start it again (0: now)
    int quick;          // consecutive quick endings
    bool given_up;
};

// Move init to $HOME before a job starts, so the job and what it starts begin
// there. If home can't be entered, use /. Logs one line when that changes.
static void enter_home(void)
{
    static bool failed_last;   // the last try failed (so the next failure is not new)
    if (chdir(HOME) == 0) {
        failed_last = false;
        return;
    }
    int err = errno;
    if (chdir("/") != 0)
        fprintf(stderr, "init: chdir /: %s\n", strerror(errno));
    if (!failed_last)
        fprintf(stderr, "init: home %s: %s; starting in /\n", HOME, strerror(err));
    failed_last = true;
}

static void job_start(struct job *j)
{
    enter_home();
    j->started = time(NULL);
    j->pid = start(j->path, j->argv);
    if (j->pid < 0) {
        fprintf(stderr, "init: %s: %s\n", j->path, strerror(errno));
        j->pid = 0;
        // started stays now: a failed spawn is a quick ending, so the
        // pause and the WM's tries apply (0 would count as a long run).
    }
}

// The job ended (or never started): plan its restart. The shell is started
// again for ever; the window manager is given up after WM_TRIES quick
// endings in a row (the shell on the UART is then what is left).
static void job_ended(struct job *j, int max_quick)
{
    time_t now = time(NULL);
    j->pid = 0;
    if (now - j->started >= QUICK_EXIT) {
        j->quick = 0;
        j->restart_at = 0;
        return;
    }
    j->quick++;
    if (max_quick > 0 && j->quick >= max_quick) {
        fprintf(stderr, "init: %s ended at once %d times; not starting it again\n",
                j->path, j->quick);
        j->given_up = true;
        return;
    }
    fprintf(stderr, "init: %s ended at once; starting it again in %d s\n",
            j->path, RETRY_PAUSE);
    j->restart_at = now + RETRY_PAUSE;
}

static void job_tick(struct job *j, pid_t ended, int max_quick)
{
    if (j->given_up)
        return;
    if (j->pid > 0 && j->pid == ended)
        job_ended(j, max_quick);
    if (j->pid == 0 && time(NULL) >= j->restart_at) {
        job_start(j);
        if (j->pid == 0)
            job_ended(j, max_quick);
    }
}

// Create the RAM drive /tmp from fs.tmp_size, before anything else starts so
// every program sees it. A bad value or a failure is reported; boot goes on.
static void make_tmp(void)
{
    char value[16];
    int cfg = ace_config_get("fs", "tmp_size", "1M", value, sizeof value);
    if (cfg != 0) {
        fprintf(stderr, "init: fs.tmp_size: %s\n", strerror(cfg));
        return;
    }
    if (value[0] == '\0' || strcmp(value, "0") == 0)
        return;
    uint32_t bytes;
    if (size_parse(value, &bytes) != 0) {
        fprintf(stderr, "init: fs.tmp_size: '%s' is not a size like 1M or 512K\n", value);
        return;
    }
    if (ace_fs_ram_create(bytes) != 0)
        fprintf(stderr, "init: fs.tmp_size: %s: %s\n", value, strerror(errno));
}

int main(void)
{
    if (setenv("PATH", PATH, 1) != 0)
        fprintf(stderr, "init: PATH not set: %s\n", strerror(errno));
    if (setenv("HOME", HOME, 1) != 0)
        fprintf(stderr, "init: HOME not set: %s\n", strerror(errno));

    make_tmp();

    char session[16];
    int cfg = ace_config_get("init", "session", "wm", session, sizeof session);
    bool want_wm = cfg == 0 && strcmp(session, "wm") == 0;
    if (cfg != 0)
        fprintf(stderr, "init: init.session: %s; starting sh only\n", strerror(cfg));
    else if (!want_wm && strcmp(session, "sh") != 0)
        fprintf(stderr, "init: init.session '%s' is not wm or sh; starting sh only\n", session);

    char *sh_argv[] = { SHELL, NULL };
    char *wm_argv[] = { WM, "-s", NULL };
    struct job sh = { .path = SHELL, .argv = sh_argv };
    struct job wm = { .path = WM, .argv = wm_argv, .given_up = !want_wm };

    ctl_open();
    bool booted = false;
    for (;;) {
        int status = 0;
        pid_t ended = waitpid(-1, &status, WNOHANG);
        if (ended < 0)
            ended = 0;   // no children yet or any more
        // An ending goes to sh or wm if theirs, else to the services.
        if (ended > 0 && ended != sh.pid && ended != wm.pid)
            svc_ended(ended, WEXITSTATUS(status));
        job_tick(&sh, ended, 0);
        job_tick(&wm, ended, WM_TRIES);
        if (!booted) {
            svc_boot();   // after sh and wm have started
            booted = true;
        }
        svc_tick();
        ctl_poll();
        if (ended == 0)
            usleep(POLL_MS * 1000);
    }
}
