// kshell's view of the address space: which addresses can be read or
// written, and safe ways to do it. Touching an address with nothing behind
// it panics the CPU, so commands check here first.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    MEM_NONE,        // nothing usable: kshell refuses it
    MEM_READ,        // readable (32-bit reads; kshell splits words into bytes)
    MEM_READ_WRITE,  // readable and byte-writable RAM
    MEM_MAPPED,      // a window the MMU maps flash (read) or PSRAM (read/write) into
} kshell_access_t;

typedef struct {
    const char *name;
    uint32_t start, end;   // end included
    kshell_access_t access;
} kshell_region_t;

// The chip's regions, sorted by start address.
extern const kshell_region_t kshell_regions[];
extern const size_t kshell_region_count;

// What the MMU maps into one stretch of a MEM_MAPPED window.
typedef struct {
    uint32_t start, end;   // CPU addresses, end included
    bool psram;            // PSRAM, else flash
    uint32_t phys;         // flash offset or PSRAM offset of start
} kshell_mapping_t;

// Fill out[] with the mapped blocks, in address order; adjacent pages that
// continue each other are merged. Returns the number found (at most max).
size_t kshell_mem_mappings(kshell_mapping_t *out, size_t max);

// True if every address in start..end (included) can be read / written.
// On false, *bad is the first address that can't.
bool kshell_mem_readable(uint32_t start, uint32_t end, uint32_t *bad);
bool kshell_mem_writable(uint32_t start, uint32_t end, uint32_t *bad);

// Read / write one byte. The address must have passed the check above.
uint8_t kshell_mem_read(uint32_t addr);
void kshell_mem_write(uint32_t addr, uint8_t value);
