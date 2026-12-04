// Built-in programs: user programs linked into the firmware, until the ELF
// loader can load them from the SD card. Each is plain C: main(argc, argv)
// with stdio on its TTY, and uses nothing from the kernel.
#pragma once

#include <stddef.h>

#include "proc.h"

typedef struct {
    const char *name;
    proc_main_t main;
    const char *help;   // usage line, "  usage   what it does\n"
} program_t;

// The built-in program called name, or NULL.
const program_t *program_find(const char *name);

// All built-in programs, for help.
extern const program_t programs[];
extern const size_t program_count;
