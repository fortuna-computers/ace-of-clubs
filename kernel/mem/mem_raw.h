// The raw allocator under mem.c: plain blocks of one kind of RAM, no
// tracking. mem_raw_esp.c is the ESP-IDF heap; host tests bring their own.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "mem.h"

// size bytes of the given kind, or NULL. MEM_FAST keeps MEM_FAST_RESERVE.
void *mem_raw_alloc(mem_kind_t kind, size_t size);

void mem_raw_free(void *ptr);

// Whether [ptr, ptr + size) lies in RAM this allocator hands out, so it can be
// read without a fault. Says nothing about whether a block is there.
bool mem_raw_in_heap(const void *ptr, size_t size);
