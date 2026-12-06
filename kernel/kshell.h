// kshell: the kernel shell, a small monitor built into the kernel for
// emergencies, debugging and temporary feature tests.
//
// It is a kernel task, not a process. Entering it freezes the computer:
// no other task runs while it is up, and on `exit` everything goes on
// exactly where it stopped. It talks to the serial terminal (UART0) itself,
// without the TTY, so it keeps working when the rest has failed.
#pragma once

#include "esp_err.h"

// Create the kshell task (and its helpers) and make the BOOT button (GPIO 0)
// a request to enter it. Call once at boot, after proc_init. A button that
// can't be set up is logged, not an error.
esp_err_t kshell_init(void);

// Enter kshell: the computer freezes and kshell takes the serial terminal.
// Returns at once; a caller on the other core may run on briefly before the
// freeze takes hold. A request while kshell runs does nothing. Any task may
// call it; programs call it as ace_kshell() (<ace.h>).
void kshell_enter(void);
