// Where a new thread's stack goes: internal RAM or PSRAM. No ESP-IDF here, so
// the rule is unit-tested on the host (proc/test/test_proc_stack.c).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define STACK_INTERNAL_MAX     (16 * 1024)   // larger stacks always go to PSRAM
#define STACK_INTERNAL_RESERVE (32 * 1024)   // internal RAM a stack never takes (Wi-Fi, lwIP, the kernel)

// True when a stack of size bytes goes to PSRAM: it is larger than
// STACK_INTERNAL_MAX, does not fit in internal RAM's largest free block, or
// would leave less than STACK_INTERNAL_RESERVE of internal RAM free.
bool proc_stack_in_psram(size_t size, size_t internal_free, size_t internal_largest);
