#include "kshell_mem.h"

#include "hal/mmu_hal.h"
#include "sdkconfig.h"
#include "soc/soc.h"

// Part of internal SRAM serves as the caches; the CPU can't use it as
// memory (reads give zeros, writes would corrupt the cache).
#define ICACHE_END (SOC_IRAM_LOW + CONFIG_ESP32S3_INSTRUCTION_CACHE_SIZE)
#define DCACHE_START (SOC_DRAM_HIGH - CONFIG_ESP32S3_DATA_CACHE_SIZE)

const kshell_region_t kshell_regions[] = {
    { "Ext. data",  SOC_DROM_LOW,      SOC_DROM_HIGH - 1,      MEM_MAPPED },
    { "DRAM",       SOC_DRAM_LOW,      DCACHE_START - 1,       MEM_READ_WRITE },
    { "D-cache",    DCACHE_START,      SOC_DRAM_HIGH - 1,      MEM_NONE },
    { "ROM",        SOC_IROM_MASK_LOW, SOC_IROM_MASK_HIGH - 1, MEM_READ },
    { "I-cache",    SOC_IRAM_LOW,      ICACHE_END - 1,         MEM_NONE },
    { "IRAM",       ICACHE_END,        SOC_IRAM_HIGH - 1,      MEM_READ },
    { "Ext. code",  SOC_IROM_LOW,      SOC_IROM_HIGH - 1,      MEM_MAPPED },
    { "RTC slow",   SOC_RTC_DATA_LOW,  SOC_RTC_DATA_HIGH - 1,  MEM_READ_WRITE },
    { "RTC fast",   SOC_RTC_DRAM_LOW,  SOC_RTC_DRAM_HIGH - 1,  MEM_READ_WRITE },
};
const size_t kshell_region_count = sizeof kshell_regions / sizeof kshell_regions[0];

// The S3 has a single MMU, id 0. The HAL lookup is used instead of
// esp_mmu_vaddr_to_paddr(), which logs an error for every unmapped page.
#define MMU_ID 0
#define MMU_PAGE (CONFIG_MMU_PAGE_SIZE)

static const kshell_region_t *region_of(uint32_t addr)
{
    for (size_t i = 0; i < kshell_region_count; i++)
        if (addr >= kshell_regions[i].start && addr <= kshell_regions[i].end)
            return &kshell_regions[i];
    return NULL;
}

static bool address_ok(uint32_t addr, bool write)
{
    const kshell_region_t *r = region_of(addr);
    if (r == NULL)
        return false;
    switch (r->access) {
    case MEM_READ:       return !write;
    case MEM_READ_WRITE: return true;
    case MEM_MAPPED: {
        uint32_t phys;
        mmu_target_t target;
        if (!mmu_hal_vaddr_to_paddr(MMU_ID, addr, &phys, &target))
            return false;
        return !write || target == MMU_TARGET_PSRAM0;
    }
    default:             return false;
    }
}

// Region bounds and MMU pages all fall on 4 KiB boundaries, so one address
// per 4 KiB block stands for the whole block.
#define BLOCK 0x1000u

static bool range_ok(uint32_t start, uint32_t end, bool write, uint32_t *bad)
{
    uint32_t addr = start;
    for (;;) {
        if (!address_ok(addr, write)) {
            *bad = addr;
            return false;
        }
        uint32_t next = (addr | (BLOCK - 1)) + 1;   // start of the next block
        if (next == 0 || next > end)                // wrapped, or past the end
            return true;
        addr = next;
    }
}

bool kshell_mem_readable(uint32_t start, uint32_t end, uint32_t *bad)
{
    return range_ok(start, end, false, bad);
}

bool kshell_mem_writable(uint32_t start, uint32_t end, uint32_t *bad)
{
    return range_ok(start, end, true, bad);
}

// The instruction buses (ROM, IRAM, flash code) only allow 32-bit reads,
// so every read takes the whole aligned word and picks the byte out of it
// (little-endian). Data RAM is fine with that too.
uint8_t kshell_mem_read(uint32_t addr)
{
    uint32_t word = *(volatile const uint32_t *)(uintptr_t)(addr & ~3u);
    return (uint8_t)(word >> (8 * (addr & 3u)));
}

void kshell_mem_write(uint32_t addr, uint8_t value)
{
    *(volatile uint8_t *)(uintptr_t)addr = value;
}

size_t kshell_mem_mappings(kshell_mapping_t *out, size_t max)
{
    size_t count = 0;
    for (size_t i = 0; i < kshell_region_count; i++) {
        const kshell_region_t *r = &kshell_regions[i];
        if (r->access != MEM_MAPPED)
            continue;
        for (uint64_t page = r->start; page <= r->end; page += MMU_PAGE) {
            uint32_t phys;
            mmu_target_t target;
            if (!mmu_hal_vaddr_to_paddr(MMU_ID, (uint32_t)page, &phys, &target))
                continue;
            bool psram = (target == MMU_TARGET_PSRAM0);
            kshell_mapping_t *last = count > 0 ? &out[count - 1] : NULL;
            if (last != NULL && last->end + 1 == page && last->psram == psram
                    && last->phys + (last->end - last->start + 1) == phys) {
                last->end += MMU_PAGE;
                continue;
            }
            if (count == max)
                return count;
            out[count++] = (kshell_mapping_t){
                .start = (uint32_t)page,
                .end = (uint32_t)page + MMU_PAGE - 1,
                .psram = psram,
                .phys = phys,
            };
        }
    }
    return count;
}
