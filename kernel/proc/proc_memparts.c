// The parts of ace_mem_parts from measured figures (proc_memparts.h). Names
// and order are the ABI's (doc/developer/ace/ace-mem.md): pages color the
// parts by position.
#include "proc_memparts.h"

#include <string.h>

static void set(ace_mem_part_t *p, const char *name, size_t bytes, int kind)
{
    memset(p, 0, sizeof *p);
    strncpy(p->name, name, sizeof p->name - 1);
    p->bytes = bytes;
    p->kind = kind;
}

// a - b, or 0 when b is larger.
static size_t minus(size_t a, size_t b)
{
    return a > b ? a - b : 0;
}

int memparts_heap(int memory, const memparts_heap_t *m, ace_mem_part_t out[ACE_MEM_PARTS_MAX])
{
    size_t outside = minus(m->chip, m->heap_total);
    size_t heap_used = minus(m->heap_total, m->free_small + m->free_big);
    switch (memory) {
    case ACE_MEM_SRAM: {
        size_t kernel = minus(heap_used, m->programs + m->stacks);
        set(&out[0], "System", outside, ACE_MEM_USED);
        set(&out[1], "Kernel", kernel, ACE_MEM_USED);
        set(&out[2], "Programs", m->programs, ACE_MEM_USED);
        set(&out[3], "Stacks", m->stacks, ACE_MEM_USED);
        break;
    }
    case ACE_MEM_PSRAM: {
        size_t kernel = outside + minus(heap_used, m->programs + m->stacks + m->ram_drive);
        set(&out[0], "Programs", m->programs, ACE_MEM_USED);
        set(&out[1], "Stacks", m->stacks, ACE_MEM_USED);
        set(&out[2], "RAM drive", m->ram_drive, ACE_MEM_USED);
        set(&out[3], "Kernel", kernel, ACE_MEM_USED);
        break;
    }
    default:
        return 0;
    }
    set(&out[4], "Fragmentation", m->free_small, ACE_MEM_FRAGMENTED);
    set(&out[5], "Free", m->free_big, ACE_MEM_FREE);
    return 6;
}

int memparts_flash(const memparts_flash_t *f, ace_mem_part_t out[ACE_MEM_PARTS_MAX])
{
    size_t boot = f->count > 0 ? f->chip : 0, settings = 0;
    size_t app = 0, app_gap = 0, rom = 0, rom_gap = 0;
    for (int i = 0; i < f->count; i++) {
        const memparts_partition_t *p = &f->parts[i];
        if (p->offset < boot)
            boot = p->offset;
        // The gap after p: up to the next partition, or the flash's end.
        size_t end = (size_t)p->offset + p->size, next = f->chip;
        for (int j = 0; j < f->count; j++)
            if (f->parts[j].offset >= end && f->parts[j].offset < next)
                next = f->parts[j].offset;
        size_t gap = minus(next, end);
        switch (p->role) {
        case MEMPARTS_APP: app += p->size; app_gap += gap; break;
        case MEMPARTS_ROM: rom += p->size; rom_gap += gap; break;
        default:           settings += p->size + gap; break;
        }
    }
    size_t firmware = f->firmware < app ? f->firmware : app;
    size_t rom_disk = f->rom < rom ? f->rom : rom;
    set(&out[0], "Boot", boot, ACE_MEM_USED);
    set(&out[1], "Settings", settings, ACE_MEM_USED);
    set(&out[2], "Firmware", firmware, ACE_MEM_USED);
    set(&out[3], "Firmware room", app - firmware + app_gap, ACE_MEM_FREE);
    set(&out[4], "ROM disk", rom_disk, ACE_MEM_USED);
    set(&out[5], "ROM disk room", rom - rom_disk + rom_gap, ACE_MEM_FREE);
    return 6;
}
