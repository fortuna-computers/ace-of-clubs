// Host unit tests for kill()'s signal table. Run with `make test` in kernel/.
#include <assert.h>
#include <signal.h>
#include <stdio.h>

#include "proc_sig.h"

int main(void)
{
    assert(proc_sig_action(0) == PROC_SIG_CHECK);
    assert(proc_sig_action(-1) == PROC_SIG_INVALID);
    assert(proc_sig_action(NSIG) == PROC_SIG_INVALID);
    assert(proc_sig_action(1000) == PROC_SIG_INVALID);

    assert(proc_sig_action(SIGTERM) == PROC_SIG_END);
    assert(proc_sig_action(SIGKILL) == PROC_SIG_END);
    assert(proc_sig_action(SIGINT) == PROC_SIG_END);
    assert(proc_sig_action(SIGHUP) == PROC_SIG_END);
    assert(proc_sig_action(SIGUSR1) == PROC_SIG_END);   // no handlers: it ends

    assert(proc_sig_action(SIGCHLD) == PROC_SIG_IGNORE);
    assert(proc_sig_action(SIGCONT) == PROC_SIG_IGNORE);
    assert(proc_sig_action(SIGWINCH) == PROC_SIG_IGNORE);

    assert(proc_sig_action(SIGSTOP) == PROC_SIG_INVALID);
    assert(proc_sig_action(SIGTSTP) == PROC_SIG_INVALID);

    printf("test_proc_sig: all passed\n");
    return 0;
}
