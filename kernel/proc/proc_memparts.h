// The parts of ace_mem_parts (<ace/mem.h>), worked out from measured figures.
// Plain C with no ESP-IDF, so it runs in host tests; proc_ace.c measures.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <ace/mem.h>

// One heap's figures, all in bytes, taken a moment apart (so they need not
// add up exactly).
typedef struct {
    size_t chip;         // the memory the chip has (512 KB SRAM, the PSRAM's size)
    size_t heap_total;   // what the heap manages of it
    size_t free_small;   // free in blocks under the fragmentation threshold
    size_t free_big;     // free in the other blocks
    size_t programs;     // processes' blocks there, headers and images included
    size_t stacks;       // program threads' stacks there
    size_t ram_drive;    // /tmp's block (PSRAM; 0 for SRAM or with no drive)
} memparts_heap_t;

// Fill out with the parts of ACE_MEM_SRAM or ACE_MEM_PSRAM and return how
// many (6); 0 for any other memory.
int memparts_heap(int memory, const memparts_heap_t *m, ace_mem_part_t out[ACE_MEM_PARTS_MAX]);

// One partition of the flash's partition table.
typedef struct {
    uint32_t offset, size;   // bytes
    enum { MEMPARTS_APP, MEMPARTS_ROM, MEMPARTS_OTHER } role;   // firmware, /sys, settings
} memparts_partition_t;

// The flash's figures: its partitions in any order, the firmware's and the
// ROM disk's image lengths.
typedef struct {
    size_t chip;   // the flash chip's size
    const memparts_partition_t *parts;
    int count;
    size_t firmware;   // the running app's image
    size_t rom;        // the /sys image
} memparts_flash_t;

// Fill out with the parts of ACE_MEM_FLASH and return how many (6). The
// space before the first partition is Boot; a gap after a partition goes to
// its part (the room after an image).
int memparts_flash(const memparts_flash_t *f, ace_mem_part_t out[ACE_MEM_PARTS_MAX]);
