// Finds PT_GNU_STACK among the program headers. Only the fields it needs are
// read, as little-endian bytes, so the same code runs on the host.
#include "loader_stack.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#define EHDR_SIZE      52           // Elf32_Ehdr
#define EHDR_PHOFF     28
#define EHDR_PHENTSIZE 42
#define EHDR_PHNUM     44
#define PHDR_SIZE      32           // Elf32_Phdr
#define PHDR_MEMSZ     20
#define PT_GNU_STACK   0x6474e551u

static uint32_t u16_at(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t u32_at(const uint8_t *p)
{
    return u16_at(p) | u16_at(p + 2) << 16;
}

int loader_elf_stack_size(loader_read_fn read, void *ctx, size_t file_size, size_t *size)
{
    *size = 0;
    uint8_t ehdr[EHDR_SIZE];
    if (file_size < sizeof ehdr)
        return -ENOEXEC;
    int err = read(ctx, 0, ehdr, sizeof ehdr);
    if (err != 0)
        return err;
    // ELFCLASS32, ELFDATA2LSB
    if (memcmp(ehdr, "\x7f" "ELF" "\x01\x01", 6) != 0)
        return -ENOEXEC;

    uint32_t phoff = u32_at(ehdr + EHDR_PHOFF);
    uint32_t phentsize = u16_at(ehdr + EHDR_PHENTSIZE);
    uint32_t phnum = u16_at(ehdr + EHDR_PHNUM);
    if (phnum == 0)
        return 0;
    if (phentsize < PHDR_SIZE || phoff > file_size
        || (uint64_t)phentsize * phnum > file_size - phoff)
        return -ENOEXEC;

    for (uint32_t i = 0; i < phnum; i++) {
        uint8_t phdr[PHDR_SIZE];
        err = read(ctx, phoff + i * phentsize, phdr, sizeof phdr);
        if (err != 0)
            return err;
        if (u32_at(phdr) == PT_GNU_STACK) {
            *size = u32_at(phdr + PHDR_MEMSZ);
            return 0;
        }
    }
    return 0;
}
