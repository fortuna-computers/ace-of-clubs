// kshell's process commands (kshell_proc.c): ps and kill.
//
// A process's tasks must run to stop, and nothing runs while kshell is up,
// so kill only records the pid; the kills happen once the computer goes on.
#pragma once

void kshell_cmd_ps(int argc, char **argv);
void kshell_cmd_kill(int argc, char **argv);

// Kill the processes kill recorded (exit 137) and forget them. Called by
// kshell_freeze.c after the computer goes on.
void kshell_apply_kills(void);
