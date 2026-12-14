// mem_raw on the ESP-IDF heap: PSRAM, or internal RAM above a reserve.
#include "mem_raw.h"

#include "esp_heap_caps.h"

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
