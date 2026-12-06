// What kill() does with each signal number. There are no signal handlers:
// a signal either ends the process (exit code 128 + signal, as a shell
// reports it) or, where Unix's default is to ignore it, does nothing. Pure
// C, host-tested (test/test_proc_sig.c).
#pragma once

typedef enum {
    PROC_SIG_INVALID,   // not a signal, or one we can't honor (stop/continue)
    PROC_SIG_CHECK,     // 0: only check that the target exists
    PROC_SIG_IGNORE,    // Unix ignores it by default: check, then nothing
    PROC_SIG_END,       // ends the target with exit code 128 + sig
} proc_sig_action_t;

proc_sig_action_t proc_sig_action(int sig);
