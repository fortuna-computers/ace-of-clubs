// Host unit tests for the parts of ace_mem_parts (proc_memparts.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "proc_memparts.h"

#define KB 1024u
#define MB (1024u * 1024u)

static size_t sum(const ace_mem_part_t *p, int n)
{
    size_t total = 0;
    for (int i = 0; i < n; i++)
        total += p[i].bytes;
    return total;
}

static void check_names(const ace_mem_part_t *p, const char *const names[6], const int kinds[6])
{
    for (int i = 0; i < 6; i++) {
        assert(strcmp(p[i].name, names[i]) == 0);
        assert(p[i].kind == kinds[i]);
    }
}

static void test_sram(void)
{
    static const char *const names[6] = { "System", "Kernel", "Programs", "Stacks",
                                          "Fragmentation", "Free" };
    static const int kinds[6] = { ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_USED,
                                  ACE_MEM_FRAGMENTED, ACE_MEM_FREE };
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    memparts_heap_t m = { .chip = 512 * KB, .heap_total = 380 * KB, .free_small = 10 * KB,
                          .free_big = 150 * KB, .programs = 20 * KB, .stacks = 32 * KB,
                          .ram_drive = 99 };   // ignored for SRAM
    assert(memparts_heap(ACE_MEM_SRAM, &m, p) == 6);
    check_names(p, names, kinds);
    assert(p[0].bytes == 132 * KB);   // System: the chip outside the heap
    assert(p[1].bytes == 168 * KB);   // Kernel: 220 used - 52
    assert(p[2].bytes == 20 * KB && p[3].bytes == 32 * KB);
    assert(p[4].bytes == 10 * KB && p[5].bytes == 150 * KB);
    assert(sum(p, 6) == 512 * KB);

    m.programs = 300 * KB;   // more than the used heap: Kernel clamps at 0
    assert(memparts_heap(ACE_MEM_SRAM, &m, p) == 6 && p[1].bytes == 0);
    m.heap_total = 600 * KB;   // a heap larger than the chip: System clamps at 0
    assert(memparts_heap(ACE_MEM_SRAM, &m, p) == 6 && p[0].bytes == 0);
}

static void test_psram(void)
{
    static const char *const names[6] = { "Programs", "Stacks", "RAM drive", "Kernel",
                                          "Fragmentation", "Free" };
    static const int kinds[6] = { ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_USED,
                                  ACE_MEM_FRAGMENTED, ACE_MEM_FREE };
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    memparts_heap_t m = { .chip = 8 * MB, .heap_total = 8 * MB - 64 * KB,
                          .free_small = 40 * KB, .free_big = 5 * MB,
                          .programs = 1 * MB, .stacks = 64 * KB, .ram_drive = 1 * MB };
    assert(memparts_heap(ACE_MEM_PSRAM, &m, p) == 6);
    check_names(p, names, kinds);
    // Used heap = 8 MB - 64 KB - 40 KB - 5 MB = 3 MB - 104 KB; Kernel =
    // (chip - heap) 64 KB + used - (1 MB + 64 KB + 1 MB) = 64 + 1024 - 168 KB.
    assert(p[3].bytes == 64 * KB + 1 * MB - 168 * KB);
    assert(sum(p, 6) == 8 * MB);

    m.ram_drive = 0;   // no drive
    assert(memparts_heap(ACE_MEM_PSRAM, &m, p) == 6 && p[2].bytes == 0);
    assert(sum(p, 6) == 8 * MB);

    m.programs = 7 * MB;   // over the used heap: Kernel is only the part outside it
    assert(memparts_heap(ACE_MEM_PSRAM, &m, p) == 6 && p[3].bytes == 64 * KB);
}

static void test_unknown_memory(void)
{
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    memparts_heap_t m = { 0 };
    assert(memparts_heap(ACE_MEM_FLASH, &m, p) == 0);
    assert(memparts_heap(99, &m, p) == 0);
}

// kernel/partitions.csv
static const memparts_partition_t real_table[] = {
    { 0x9000, 0x6000, MEMPARTS_OTHER },     // nvs
    { 0xF000, 0x1000, MEMPARTS_OTHER },     // phy_init
    { 0x10000, 0x200000, MEMPARTS_APP },    // factory
    { 0x210000, 0xDF0000, MEMPARTS_ROM },   // rom
};

static void test_flash_real_table(void)
{
    static const char *const names[6] = { "Boot", "Settings", "Firmware", "Firmware room",
                                          "ROM disk", "ROM disk room" };
    static const int kinds[6] = { ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_USED, ACE_MEM_FREE,
                                  ACE_MEM_USED, ACE_MEM_FREE };
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    memparts_flash_t f = { .chip = 16 * MB, .parts = real_table, .count = 4,
                           .firmware = 1500 * KB, .rom = 7 * MB };
    assert(memparts_flash(&f, p) == 6);
    check_names(p, names, kinds);
    assert(p[0].bytes == 36 * KB && p[1].bytes == 28 * KB);
    assert(p[2].bytes == 1500 * KB && p[3].bytes == 2 * MB - 1500 * KB);
    assert(p[4].bytes == 7 * MB && p[5].bytes == 0xDF0000 - 7 * MB);
    assert(sum(p, 6) == 16 * MB);
}

static void test_flash_gaps_and_oversized_images(void)
{
    // Out of order, a gap after the app and after the last partition.
    const memparts_partition_t table[] = {
        { 0x300000, 0x100000, MEMPARTS_ROM },
        { 0x9000, 0x7000, MEMPARTS_OTHER },
        { 0x10000, 0x200000, MEMPARTS_APP },
    };
    ace_mem_part_t p[ACE_MEM_PARTS_MAX];
    memparts_flash_t f = { .chip = 16 * MB, .parts = table, .count = 3,
                           .firmware = 3 * MB, .rom = 2 * MB };   // both larger than their partition
    assert(memparts_flash(&f, p) == 6);
    assert(p[0].bytes == 0x9000 && p[1].bytes == 0x7000);
    assert(p[2].bytes == 0x200000 && p[3].bytes == 0x300000 - 0x210000);   // room: only the gap
    assert(p[4].bytes == 0x100000 && p[5].bytes == 16 * MB - 0x400000);
    assert(sum(p, 6) == 16 * MB);
}

int main(void)
{
    test_sram();
    test_psram();
    test_unknown_memory();
    test_flash_real_table();
    test_flash_gaps_and_oversized_images();
    printf("test_proc_memparts: all tests passed\n");
    return 0;
}
