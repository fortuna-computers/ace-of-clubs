// kshell: the kernel shell, a small monitor built into the kernel.
//
// It reads command lines from a TTY and runs them (ram, ps, ls...). It
// needs little more than the TTY, so it keeps working when the rest has
// failed. It is not the everyday shell (sh is): it runs on its own TTY
// (TTY_KSHELL) and takes the serial terminal over when entered, from the
// BOOT button or a program (ace_kshell, sh's `kshell`). Its `exit` gives the
// terminal back to TTY_UART, where whatever ran goes on.
#pragma once

#include "drivers/tty.h"
#include "esp_err.h"

// Start the task that brings kshell up on request, and make the BOOT button
// (GPIO 0) such a request. Call once at boot, after proc_init. A button
// that can't be set up is logged, not an error.
esp_err_t kshell_init(void);

// Show kshell on the serial terminal: switch the graphics card to terminal
// mode, start kshell as a process (parent: the kernel) on TTY_KSHELL and
// show that TTY. If kshell is running already, nothing happens. Returns at
// once; the caller's own writes to TTY_UART then wait until kshell exits.
// Programs call it as ace_kshell() (<ace.h>).
void kshell_enter(void);

// Print the banner, then read and run commands from tty until `exit`.
// The command history and current directory stay for the next run.
void kshell_run(tty_t *tty);
