// Reads the DT_NEEDED names: finds PT_DYNAMIC among the program headers,
// walks its entries, and reads each name from the string table (DT_STRTAB,
// an address: mapped to a file offset through the PT_LOAD headers). Only
// the fields it needs are read, as little-endian bytes, so the same code
// runs on the host.
#include "loader_needed.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define EHDR_SIZE      52           // Elf32_Ehdr
#define EHDR_PHOFF     28
#define EHDR_PHENTSIZE 42
#define EHDR_PHNUM     44
#define PHDR_SIZE      32           // Elf32_Phdr
#define PHDR_OFFSET    4
#define PHDR_VADDR     8
#define PHDR_FILESZ    16
#define PT_LOAD        1u
#define PT_DYNAMIC     2u
#define DYN_SIZE       8            // Elf32_Dyn
#define DT_NULL        0u
#define DT_NEEDED      1u
#define DT_STRTAB      5u
#define DT_STRSZ       10u
#define LOAD_MAX       8            // PT_LOAD headers kept for the address map

static uint32_t u16_at(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t u32_at(const uint8_t *p)
{
    return u16_at(p) | u16_at(p + 2) << 16;
}

typedef struct {
    uint32_t offset, vaddr, filesz;
} segment_t;

// Whether [offset, offset + size) lies inside the file.
static bool in_file(uint32_t offset, uint32_t size, size_t file_size)
{
    return offset <= file_size && size <= file_size - offset;
}

int loader_elf_needed(loader_read_fn read, void *ctx, size_t file_size,
                      char names[LOADER_NEEDED_MAX][LOADER_NEEDED_NAME_MAX], int *count)
{
    *count = 0;
    uint8_t ehdr[EHDR_SIZE];
    if (file_size < sizeof ehdr)
        return -ENOEXEC;
    int err = read(ctx, 0, ehdr, sizeof ehdr);
    if (err != 0)
        return err;
    if (memcmp(ehdr, "\x7f" "ELF" "\x01\x01", 6) != 0)   // ELFCLASS32, ELFDATA2LSB
        return -ENOEXEC;
    uint32_t phoff = u32_at(ehdr + EHDR_PHOFF);
    uint32_t phentsize = u16_at(ehdr + EHDR_PHENTSIZE);
    uint32_t phnum = u16_at(ehdr + EHDR_PHNUM);
    if (phnum == 0)
        return 0;
    if (phentsize < PHDR_SIZE || phoff > file_size
        || (uint64_t)phentsize * phnum > file_size - phoff)
        return -ENOEXEC;

    segment_t loads[LOAD_MAX], dynamic = { 0 };
    int load_count = 0;
    bool has_dynamic = false;
    for (uint32_t i = 0; i < phnum; i++) {
        uint8_t phdr[PHDR_SIZE];
        err = read(ctx, phoff + i * phentsize, phdr, sizeof phdr);
        if (err != 0)
            return err;
        segment_t seg = { u32_at(phdr + PHDR_OFFSET), u32_at(phdr + PHDR_VADDR),
                          u32_at(phdr + PHDR_FILESZ) };
        if (u32_at(phdr) == PT_LOAD && load_count < LOAD_MAX) {
            loads[load_count++] = seg;
        } else if (u32_at(phdr) == PT_DYNAMIC) {
            dynamic = seg;
            has_dynamic = true;
        }
    }
    if (!has_dynamic)
        return 0;
    if (!in_file(dynamic.offset, dynamic.filesz, file_size))
        return -ENOEXEC;

    // The entries first: DT_STRTAB may come after the DT_NEEDED ones.
    uint32_t needed[LOADER_NEEDED_MAX];
    int needed_count = 0;
    uint32_t strtab = 0, strsz = 0;
    bool has_strtab = false;
    for (uint32_t at = 0; at + DYN_SIZE <= dynamic.filesz; at += DYN_SIZE) {
        uint8_t dyn[DYN_SIZE];
        err = read(ctx, dynamic.offset + at, dyn, sizeof dyn);
        if (err != 0)
            return err;
        uint32_t tag = u32_at(dyn), value = u32_at(dyn + 4);
        if (tag == DT_NULL)
            break;
        if (tag == DT_NEEDED) {
            if (needed_count == LOADER_NEEDED_MAX)
                return -ENOEXEC;
            needed[needed_count++] = value;
        } else if (tag == DT_STRTAB) {
            strtab = value;
            has_strtab = true;
        } else if (tag == DT_STRSZ) {
            strsz = value;
        }
    }
    if (needed_count == 0)
        return 0;
    if (!has_strtab)
        return -ENOEXEC;

    // The string table's place in the file.
    uint32_t strtab_offset = 0;
    bool mapped = false;
    for (int i = 0; i < load_count && !mapped; i++) {
        if (strtab >= loads[i].vaddr && strtab - loads[i].vaddr < loads[i].filesz) {
            strtab_offset = loads[i].offset + (strtab - loads[i].vaddr);
            uint32_t room = loads[i].filesz - (strtab - loads[i].vaddr);
            if (strsz == 0 || strsz > room)
                strsz = room;   // missing or too big: up to the segment's end
            mapped = true;
        }
    }
    if (!mapped || !in_file(strtab_offset, strsz, file_size))
        return -ENOEXEC;

    for (int i = 0; i < needed_count; i++) {
        if (needed[i] >= strsz)
            return -ENOEXEC;
        uint32_t len = strsz - needed[i];
        if (len > LOADER_NEEDED_NAME_MAX)
            len = LOADER_NEEDED_NAME_MAX;
        err = read(ctx, strtab_offset + needed[i], names[i], len);
        if (err != 0)
            return err;
        if (memchr(names[i], '\0', len) == NULL || names[i][0] == '\0')
            return -ENOEXEC;   // runs past the table, too long, or empty
    }
    *count = needed_count;
    return 0;
}
