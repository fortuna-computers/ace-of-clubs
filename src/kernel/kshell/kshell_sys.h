// kshell's system inspection commands (kshell_sys.c): heap and tasks.
#pragma once

#include "drivers/tty.h"

void kshell_cmd_heap(tty_t *tty, int argc, char **argv);
void kshell_cmd_tasks(tty_t *tty, int argc, char **argv);
