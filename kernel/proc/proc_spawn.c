// Starting and waiting for processes, for programs: a subset of POSIX's
// posix_spawn (no fork here), waitpid, system, getpid and the terminal's
// foreground process group (tcsetpgrp). Programs reach these through
// sdk/symbols.txt.
//
// The subset (DECISIONS 2026-12-05, "Program-facing spawn"):
// - A child gets only fds 0, 1 and 2, the caller's or what adddup2 put
//   there (the kernel's stdio[3]); addclose of an fd above 2 is accepted
//   and does nothing, since the child does not get it anyway.
// - envp must be NULL or the caller's environ: the child inherits the
//   caller's environment.
// - The only attribute flag is POSIX_SPAWN_SETPGROUP.
// Anything else fails with ENOTSUP instead of being ignored.
#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "drivers/tty.h"
#include "esp_log.h"
#include "file.h"
#include "path.h"
#include "proc_fd.h"
#include "proc_env.h"
#include "proc_own.h"

static const char *TAG = "proc";

#define DEFAULT_PATH "/sys/sh:/sys/wm:/sd/bin"   // posix_spawnp's search path when PATH is unset
#define SYSTEM_SHELL "/sys/sh/sh"   // what system() runs a command with

// The objects behind newlib's opaque posix_spawn types.
struct __posix_spawn_file_actions {
    int stdio[3];   // the caller's fd that becomes the child's 0, 1, 2
};

struct __posix_spawnattr {
    short flags;
    pid_t pgroup;
};

int proc_posix_spawn_file_actions_init(posix_spawn_file_actions_t *fa)
{
    *fa = proc_malloc(sizeof **fa);
    if (*fa == NULL)
        return ENOMEM;
    **fa = (struct __posix_spawn_file_actions){ .stdio = { 0, 1, 2 } };
    return 0;
}

int proc_posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *fa)
{
    proc_free(*fa);
    *fa = NULL;
    return 0;
}

// fd becomes the child's newfd. The actions run in order in the child, so
// a source fd 0..2 means whatever the child has there by now ("2>&1" after
// "> file" sends both to the file).
int proc_posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *fa, int fd, int newfd)
{
    if (fd < 0 || fd >= PROC_FILES_MAX || newfd < 0 || newfd >= PROC_FILES_MAX)
        return EBADF;
    if (newfd > 2)
        return ENOTSUP;   // a child gets only fds 0, 1 and 2
    (*fa)->stdio[newfd] = fd <= 2 ? (*fa)->stdio[fd] : fd;
    return 0;
}

int proc_posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *fa, int fd)
{
    (void)fa;
    if (fd < 0 || fd >= PROC_FILES_MAX)
        return EBADF;
    return fd > 2 ? 0 : ENOTSUP;   // a child starts with 0, 1 and 2 open
}

int proc_posix_spawnattr_init(posix_spawnattr_t *attr)
{
    *attr = proc_malloc(sizeof **attr);
    if (*attr == NULL)
        return ENOMEM;
    **attr = (struct __posix_spawnattr){ 0 };
    return 0;
}

int proc_posix_spawnattr_destroy(posix_spawnattr_t *attr)
{
    proc_free(*attr);
    *attr = NULL;
    return 0;
}

int proc_posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags)
{
    if (flags & ~POSIX_SPAWN_SETPGROUP)
        return ENOTSUP;
    (*attr)->flags = flags;
    return 0;
}

int proc_posix_spawnattr_getflags(const posix_spawnattr_t *attr, short *flags)
{
    *flags = (*attr)->flags;
    return 0;
}

int proc_posix_spawnattr_setpgroup(posix_spawnattr_t *attr, pid_t pgroup)
{
    if (pgroup < 0)
        return EINVAL;
    (*attr)->pgroup = pgroup;
    return 0;
}

int proc_posix_spawnattr_getpgroup(const posix_spawnattr_t *attr, pid_t *pgroup)
{
    *pgroup = (*attr)->pgroup;
    return 0;
}

// envp may be NULL or the caller's own environ, both meaning "inherit".
static bool inherits_env(char *const envp[])
{
    if (envp == NULL)
        return true;
    proc_rec_t *rec = proc_lock_self();
    // An empty environment has rec->env NULL, but the program sees a static
    // empty array as its environ.
    bool same = rec != NULL && (envp == rec->env || envp == proc_env_for_program(rec->env));
    proc_unlock();
    return same;
}

// Spawn the program at path (absolute or relative); an errno value or 0.
static int spawn_at(pid_t *pid, const char *path, const posix_spawn_file_actions_t *fa,
                    const posix_spawnattr_t *attr, char *const argv[])
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err != 0)
        return -err;
    int argc = 0;
    while (argv[argc] != NULL)
        argc++;
    static const int same_stdio[3] = { 0, 1, 2 };
    const int *stdio = fa != NULL && *fa != NULL ? (*fa)->stdio : same_stdio;
    int pgid = PROC_PGID_INHERIT;
    if (attr != NULL && *attr != NULL && ((*attr)->flags & POSIX_SPAWN_SETPGROUP))
        pgid = (*attr)->pgroup;   // 0 is PROC_PGID_NEW, as in POSIX
    int got = proc_spawn_file(full, argc, argv, NULL, stdio, pgid);
    if (got < 0)
        return -got;
    if (pid != NULL)
        *pid = got;
    return 0;
}

static int check_args(const char *path, char *const argv[], char *const envp[])
{
    if (path == NULL || argv == NULL)
        return EINVAL;
    if (!inherits_env(envp)) {
        ESP_LOGW(TAG, "posix_spawn %s: only NULL or environ is supported as envp", path);
        return ENOTSUP;
    }
    return 0;
}

int proc_posix_spawn(pid_t *pid, const char *path, const posix_spawn_file_actions_t *fa,
                     const posix_spawnattr_t *attr, char *const argv[], char *const envp[])
{
    int err = check_args(path, argv, envp);
    return err != 0 ? err : spawn_at(pid, path, fa, attr, argv);
}

// Like posix_spawn, but a file name without '/' is looked for in the
// directories of PATH, in order; an empty entry is the current directory.
int proc_posix_spawnp(pid_t *pid, const char *file, const posix_spawn_file_actions_t *fa,
                      const posix_spawnattr_t *attr, char *const argv[], char *const envp[])
{
    int err = check_args(file, argv, envp);
    if (err != 0)
        return err;
    if (strchr(file, '/') != NULL)
        return spawn_at(pid, file, fa, attr, argv);
    if (file[0] == '\0')
        return ENOENT;

    const char *path = proc_getenv("PATH");
    if (path == NULL)
        path = DEFAULT_PATH;
    err = ENOENT;
    for (const char *dir = path;; ) {
        size_t len = strcspn(dir, ":");
        char full[PATH_SIZE];
        int n = len == 0 ? snprintf(full, sizeof full, "%s", file)
                         : snprintf(full, sizeof full, "%.*s/%s", (int)len, dir, file);
        if (n >= 0 && (size_t)n < sizeof full) {
            err = spawn_at(pid, full, fa, attr, argv);
            if (err != ENOENT)
                return err;   // started, or found but failed
        }
        if (dir[len] == '\0')
            return ENOENT;
        dir += len + 1;
    }
}

pid_t proc_libc_waitpid(pid_t pid, int *status, int options)
{
    if (options & ~WNOHANG) {
        errno = EINVAL;
        return -1;
    }
    int code;
    int got = proc_waitpid(pid, &code, (options & WNOHANG) != 0);
    if (got < 0) {
        errno = -got;
        return -1;
    }
    // Every end is an exit (WIFEXITED); a stop shows as 128 + signal, the
    // way a shell's $? shows one (130 for Ctrl-C).
    if (got > 0 && status != NULL)
        *status = (code & 0xff) << 8;
    return got;
}

// The command runs as `sh -c COMMAND`, in the caller's process group. On
// Unix the caller ignores Ctrl-C meanwhile and only the command stops;
// without signals both stop (OPEN_QUESTIONS). Returns the shell's wait
// status (WEXITSTATUS: the command's exit code, 127 when not found), or
// -1 with errno set when the shell can't be started.
int proc_system(const char *command)
{
    if (command == NULL) {
        struct stat st;
        return stat(SYSTEM_SHELL, &st) == 0;   // is there a shell to run commands?
    }
    fflush(stdout);   // the caller's output first, as it was written
    char *argv[] = { "sh", "-c", (char *)command, NULL };
    pid_t pid;
    int err = spawn_at(&pid, SYSTEM_SHELL, NULL, NULL, argv);
    if (err != 0) {
        errno = err;
        return -1;
    }
    int status;
    if (proc_libc_waitpid(pid, &status, 0) != pid)
        return -1;
    return status;
}

pid_t proc_getpid(void)
{
    return proc_self();
}

// The terminal at fd, or NULL with errno set (EBADF, ENOTTY).
tty_t *proc_tty_at(int fd, const char *call)
{
    int err;
    file_t *f = proc_file_peek(fd, call, &err);   // a TTY outlives any fd
    if (f == NULL) {
        errno = -err;
        return NULL;
    }
    tty_t *tty = file_tty(f);
    if (tty == NULL)
        errno = ENOTTY;
    return tty;
}

// pgid 0 means no foreground group: Ctrl-C then stops nothing. A shell sets
// it while it reads a command, since it cannot ignore Ctrl-C (no signals).
int proc_tcsetpgrp(int fd, pid_t pgid)
{
    tty_t *tty = proc_tty_at(fd, "tcsetpgrp");
    if (tty == NULL)
        return -1;
    if (pgid < 0) {
        errno = EINVAL;
        return -1;
    }
    proc_lock_self();
    bool exists = pgid == 0 || proc_group_exists_locked(pgid);
    proc_unlock();
    if (!exists) {
        errno = EPERM;
        return -1;
    }
    tty_set_foreground(tty, pgid);
    return 0;
}

pid_t proc_tcgetpgrp(int fd)
{
    tty_t *tty = proc_tty_at(fd, "tcgetpgrp");
    return tty != NULL ? tty_get_foreground(tty) : -1;
}
