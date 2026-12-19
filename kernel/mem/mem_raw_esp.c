// mem_raw on the ESP-IDF heap: PSRAM, or internal RAM above a reserve.
#include "mem_raw.h"

#include "esp_heap_caps.h"
#include "esp_memory_utils.h"

#define PSRAM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define FAST_CAPS  (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

void *mem_raw_alloc(mem_kind_t kind, size_t size)
{
    if (kind == MEM_PSRAM)
        return heap_caps_malloc(size, PSRAM_CAPS);
    // Another task may allocate between the check and the malloc; the
    // reserve is a floor for programs, not a hard guarantee.
    if (heap_caps_get_free_size(FAST_CAPS) < size + MEM_FAST_RESERVE)
        return NULL;
    return heap_caps_malloc(size, FAST_CAPS);
}

void mem_raw_free(void *ptr)
{
    heap_caps_free(ptr);
}

bool mem_raw_in_heap(const void *ptr, size_t size)
{
    const char *end = (const char *)ptr + size;
    if (end < (const char *)ptr)
        return false;
    return (esp_ptr_internal(ptr) && esp_ptr_internal(end - 1)) ||
           (esp_ptr_external_ram(ptr) && esp_ptr_external_ram(end - 1));
}

void mem_heap_info(mem_kind_t kind, mem_heap_info_t *out)
{
    uint32_t caps = kind == MEM_PSRAM ? PSRAM_CAPS : FAST_CAPS;
    multi_heap_info_t info;
    heap_caps_get_info(&info, caps);
    out->total = heap_caps_get_total_size(caps);
    out->free = info.total_free_bytes;
    out->largest = info.largest_free_block;
    out->min_free = info.minimum_free_bytes;
}

typedef struct {
    size_t small_below, small, big;
} free_split_t;

// Runs with the heap locked: it only adds numbers (no allocation, no logging).
static bool add_free_block(walker_heap_into_t heap, walker_block_info_t block, void *user)
{
    (void)heap;
    free_split_t *split = user;
    if (!block.used) {
        if (block.size < split->small_below)
            split->small += block.size;
        else
            split->big += block.size;
    }
    return true;
}

void mem_heap_free_split(mem_kind_t kind, size_t small_below, size_t *small, size_t *big)
{
    free_split_t split = { .small_below = small_below };
    heap_caps_walk(kind == MEM_PSRAM ? PSRAM_CAPS : FAST_CAPS, add_free_block, &split);
    *small = split.small;
    *big = split.big;
}
