// kshell's process commands (kshell_proc.c): running built-in programs in
// the foreground or background, ps and kill.
#pragma once

#include <stdbool.h>

#include "drivers/tty.h"

// Run argv[0] if it is a built-in program; a last word "&" runs it in the
// background. Returns false (doing nothing) when there is no such program.
bool kshell_run_program(tty_t *tty, int argc, char **argv);

// Report and collect background programs that have ended. Call before
// each prompt.
void kshell_reap_jobs(tty_t *tty);

void kshell_cmd_ps(tty_t *tty, int argc, char **argv);
void kshell_cmd_kill(tty_t *tty, int argc, char **argv);
