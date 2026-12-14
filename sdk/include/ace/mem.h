// Ace of Clubs: system memory (DECISIONS "Processes page and ace_mem_info
// (9.4g)"). What each process holds is in ace_proc_list (<ace/proc.h>).
#pragma once

#include <stddef.h>

// One heap, in bytes.
typedef struct {
    size_t total;      // bytes the heap has
    size_t free;       // bytes free now
    size_t largest;    // the largest free block: the biggest single malloc that can succeed
    size_t min_free;   // the lowest `free` has been since boot
} ace_heap_info_t;

typedef struct {
    ace_heap_info_t internal;   // internal RAM (ace_malloc_fast; shared with the kernel)
    ace_heap_info_t psram;      // PSRAM (malloc)
} ace_mem_info_t;

// Fill *out. -1 and EFAULT when out is NULL. The numbers are the heap as it
// is: ace_malloc_fast still refuses to go below 64 KB of internal RAM free.
int ace_mem_info(ace_mem_info_t *out);
