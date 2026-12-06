// kill() for programs: POSIX names and numbers on top of proc_kill. With no
// signal handlers, a signal ends its target with exit code 128 + sig (what
// waitpid and a shell report), or does nothing where Unix ignores it by
// default (proc_sig.c).
#include <errno.h>
#include <stdbool.h>
#include <sys/types.h>

#include "proc.h"
#include "proc_own.h"
#include "proc_sig.h"

#define INIT_PID 1

// Whether a process with this pid (group > 0: any in that group) exists,
// ended ones not yet waited for included, as POSIX's kill counts them.
static bool target_exists(int pid, int group)
{
    proc_info_t list[PROC_MAX];
    size_t count = proc_list(list, PROC_MAX);
    for (size_t i = 0; i < count; i++)
        if (group > 0 ? list[i].pgid == group : list[i].pid == pid)
            return true;
    return false;
}

int proc_libc_kill(pid_t pid, int sig)
{
    proc_sig_action_t action = proc_sig_action(sig);
    if (action == PROC_SIG_INVALID || pid == -1) {   // -1 would be "everyone"
        errno = EINVAL;
        return -1;
    }

    proc_rec_t *rec = proc_lock_self();
    int self = rec != NULL ? rec->info.pid : 0;
    int self_group = rec != NULL ? rec->info.pgid : 0;
    proc_unlock();

    int group = pid == 0 ? self_group : pid < 0 ? -pid : 0;
    if (!target_exists(pid, group)) {
        errno = ESRCH;
        return -1;
    }
    if (action != PROC_SIG_END)
        return 0;
    // Like Unix, init can't be ended this way: it would leave no shell.
    if (pid == INIT_PID) {
        errno = EPERM;
        return -1;
    }

    int code = 128 + sig;
    if (group > 0) {
        proc_kill_group(group, code);   // -ESRCH: only ended ones, or only the caller
        if (group == self_group)
            proc_exit(code);
        return 0;
    }
    if (pid == self)
        proc_exit(code);
    proc_kill(pid, code);   // -ESRCH: it has ended already, which counts as done
    return 0;
}
