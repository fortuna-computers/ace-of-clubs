// kshell's process commands (kshell_proc.c): running programs in the
// foreground or background, ps and kill.
#pragma once

#include "drivers/tty.h"

// Run the program file argv[0], a path relative to the current directory
// ("hello" in /rom, or "/rom/hello"); a last word "&" runs it in the
// background. Says so on the TTY when it can't.
void kshell_run_program(tty_t *tty, int argc, char **argv);

// Report and collect background programs that have ended. Call before
// each prompt.
void kshell_reap_jobs(tty_t *tty);

void kshell_cmd_ps(tty_t *tty, int argc, char **argv);
void kshell_cmd_kill(tty_t *tty, int argc, char **argv);
