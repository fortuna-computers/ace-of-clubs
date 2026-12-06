// The raw allocator under mem.c: plain blocks of one kind of RAM, no
// tracking. mem_raw_esp.c is the ESP-IDF heap; host tests bring their own.
#pragma once

#include <stddef.h>

#include "mem.h"

// size bytes of the given kind, or NULL. MEM_FAST keeps MEM_FAST_RESERVE.
void *mem_raw_alloc(mem_kind_t kind, size_t size);

void mem_raw_free(void *ptr);
