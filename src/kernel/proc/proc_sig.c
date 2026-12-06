#include "proc_sig.h"

#include <signal.h>
#include <stddef.h>

#ifndef NSIG
#define NSIG 32
#endif

// Signals whose Unix default is not to end the process. Ignored ones keep
// that default; stop ones would need job control, so kill() refuses them
// (EINVAL, "an unsupported signal" in POSIX's words).
static const struct {
    int sig;
    proc_sig_action_t action;
} exceptions[] = {
    { SIGCHLD, PROC_SIG_IGNORE },
    { SIGURG, PROC_SIG_IGNORE },
#ifdef SIGWINCH
    { SIGWINCH, PROC_SIG_IGNORE },
#endif
    { SIGCONT, PROC_SIG_IGNORE },   // nothing is ever stopped
    { SIGSTOP, PROC_SIG_INVALID },
    { SIGTSTP, PROC_SIG_INVALID },
    { SIGTTIN, PROC_SIG_INVALID },
    { SIGTTOU, PROC_SIG_INVALID },
};

proc_sig_action_t proc_sig_action(int sig)
{
    if (sig == 0)
        return PROC_SIG_CHECK;
    if (sig < 0 || sig >= NSIG)
        return PROC_SIG_INVALID;
    for (size_t i = 0; i < sizeof exceptions / sizeof exceptions[0]; i++)
        if (exceptions[i].sig == sig)
            return exceptions[i].action;
    return PROC_SIG_END;
}
