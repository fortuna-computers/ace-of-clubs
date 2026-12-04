// kshell: the kernel shell, a small monitor built into the kernel.
//
// It reads command lines from a TTY and runs them (ram, wram, help). It
// needs nothing but the TTY, so it keeps working when the rest has failed.
#pragma once

#include "drivers/tty.h"

// Print the welcome message, then read and run commands from tty forever.
void kshell_run(tty_t *tty);
