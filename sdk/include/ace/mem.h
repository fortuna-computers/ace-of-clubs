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

// The memories ace_mem_parts splits (DECISIONS "Memory page and ace_mem_parts
// (9.28)"; doc/developer/ace/ace-mem.md lists each one's parts).
enum { ACE_MEM_SRAM, ACE_MEM_PSRAM, ACE_MEM_FLASH };

// What a part's bytes are.
enum { ACE_MEM_USED, ACE_MEM_FRAGMENTED, ACE_MEM_FREE };

#define ACE_MEM_PARTS_MAX 8    // the most parts one memory has
#define ACE_MEM_NAME_MAX 16    // size of ace_mem_part_t.name, NUL included

typedef struct {
    char name[ACE_MEM_NAME_MAX];   // "Programs", "Fragmentation", ...
    size_t bytes;
    int kind;                      // ACE_MEM_USED, ACE_MEM_FRAGMENTED or ACE_MEM_FREE
} ace_mem_part_t;

// Split one memory (ACE_MEM_SRAM, ACE_MEM_PSRAM or ACE_MEM_FLASH) into named
// parts, piled in a fixed order (a part of 0 bytes is still listed). Fills
// up to max of them into out and returns how many (0 when max <= 0); -1
// with errno EINVAL for an unknown memory, EFAULT when out is NULL and
// max > 0.
int ace_mem_parts(int memory, ace_mem_part_t *out, int max);
