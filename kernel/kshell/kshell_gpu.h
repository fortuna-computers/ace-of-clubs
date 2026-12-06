// kshell's graphics card link command (kshell_gpu.c): link state, raw
// bytes, resync and clock, for bench tests and poking at the card.
#pragma once

#include "drivers/tty.h"

void kshell_cmd_gpu(tty_t *tty, int argc, char **argv);
