// Host unit tests for reading the DT_NEEDED names (loader_needed.c). Run
// with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loader_needed.h"

#define PT_LOAD    1u
#define PT_DYNAMIC 2u
#define DT_NEEDED  1u
#define DT_STRTAB  5u
#define DT_STRSZ   10u

#define PHDRS   52      // program headers: PT_LOAD, then PT_DYNAMIC
#define DYNAMIC 160     // the dynamic section's file offset
#define STRTAB  400     // the string table's file offset
#define VADDR   0x1000  // where the PT_LOAD segment (file offset 0) is mapped

typedef struct {
    uint8_t bytes[1024];
    size_t size;
    int dyn_count;      // entries written so far
    uint32_t str_used;  // bytes of the string table used
} file_t;

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void set_phdr(file_t *f, int index, uint32_t type, uint32_t offset, uint32_t vaddr,
                     uint32_t filesz)
{
    uint8_t *p = f->bytes + PHDRS + index * 32;
    put32(p, type);
    put32(p + 4, offset);
    put32(p + 8, vaddr);
    put32(p + 16, filesz);
}

// A file with one PT_LOAD over the whole file and, if with_dynamic, a
// PT_DYNAMIC of 12 entries (DT_NULL-filled) at DYNAMIC.
static void make_elf(file_t *f, bool with_dynamic)
{
    memset(f, 0, sizeof *f);
    f->size = sizeof f->bytes;
    memcpy(f->bytes, "\x7f" "ELF" "\x01\x01\x01", 7);
    put32(f->bytes + 28, PHDRS);
    put16(f->bytes + 42, 32);
    put16(f->bytes + 44, with_dynamic ? 2 : 1);
    set_phdr(f, 0, PT_LOAD, 0, VADDR, (uint32_t)f->size);
    if (with_dynamic)
        set_phdr(f, 1, PT_DYNAMIC, DYNAMIC, VADDR + DYNAMIC, 12 * 8);
    f->str_used = 1;    // offset 0: the empty name
}

static void add_dyn(file_t *f, uint32_t tag, uint32_t value)
{
    uint8_t *p = f->bytes + DYNAMIC + f->dyn_count++ * 8;
    put32(p, tag);
    put32(p + 4, value);
}

// Adds name to the string table and a DT_NEEDED entry for it.
static void add_needed(file_t *f, const char *name)
{
    add_dyn(f, DT_NEEDED, f->str_used);
    memcpy(f->bytes + STRTAB + f->str_used, name, strlen(name) + 1);
    f->str_used += (uint32_t)strlen(name) + 1;
}

static void add_strtab(file_t *f)
{
    add_dyn(f, DT_STRTAB, VADDR + STRTAB);
    add_dyn(f, DT_STRSZ, f->str_used);
}

static int read_file(void *ctx, size_t offset, void *buf, size_t len)
{
    file_t *f = ctx;
    assert(offset + len <= f->size);
    memcpy(buf, f->bytes + offset, len);
    return 0;
}

static char names[LOADER_NEEDED_MAX][LOADER_NEEDED_NAME_MAX];

static int needed(file_t *f, int *count)
{
    return loader_elf_needed(read_file, f, f->size, names, count);
}

static void test_no_dynamic_section(void)
{
    file_t f;
    make_elf(&f, false);
    int count = -1;
    assert(needed(&f, &count) == 0 && count == 0);
}

static void test_no_needed_entry(void)
{
    file_t f;
    make_elf(&f, true);
    add_strtab(&f);
    int count = -1;
    assert(needed(&f, &count) == 0 && count == 0);
}

static void test_three_names_in_order(void)
{
    file_t f;
    make_elf(&f, true);
    add_needed(&f, "libui.so.1");
    add_needed(&f, "libwm.so.1");
    add_needed(&f, "/sd/lib/libx.so.2");
    add_strtab(&f);   // after the DT_NEEDED entries, as GNU ld writes them
    int count;
    assert(needed(&f, &count) == 0 && count == 3);
    assert(strcmp(names[0], "libui.so.1") == 0);
    assert(strcmp(names[1], "libwm.so.1") == 0);
    assert(strcmp(names[2], "/sd/lib/libx.so.2") == 0);
}

static void test_name_past_the_string_table(void)
{
    file_t f;
    make_elf(&f, true);
    add_needed(&f, "libui.so.1");
    add_dyn(&f, DT_STRTAB, VADDR + STRTAB);
    add_dyn(&f, DT_STRSZ, 5);           // the table ends inside the name
    int count;
    assert(needed(&f, &count) == -ENOEXEC && count == 0);

    make_elf(&f, true);
    add_dyn(&f, DT_NEEDED, 500);        // offset beyond the table
    add_needed(&f, "a");
    add_strtab(&f);
    assert(needed(&f, &count) == -ENOEXEC);
}

static void test_name_too_long(void)
{
    file_t f;
    make_elf(&f, true);
    char name[LOADER_NEEDED_NAME_MAX + 1];
    memset(name, 'x', sizeof name - 1);
    name[sizeof name - 1] = '\0';
    add_needed(&f, name);
    add_strtab(&f);
    int count;
    assert(needed(&f, &count) == -ENOEXEC);
}

static void test_too_many_names(void)
{
    file_t f;
    make_elf(&f, true);
    for (int i = 0; i <= LOADER_NEEDED_MAX; i++)
        add_needed(&f, "liba.so.1");
    add_strtab(&f);
    int count;
    assert(needed(&f, &count) == -ENOEXEC);
}

static void test_string_table_outside_every_segment(void)
{
    file_t f;
    make_elf(&f, true);
    add_needed(&f, "libui.so.1");
    add_dyn(&f, DT_STRTAB, 0x80000);
    int count;
    assert(needed(&f, &count) == -ENOEXEC);

    make_elf(&f, true);
    add_needed(&f, "libui.so.1");       // DT_NEEDED with no DT_STRTAB at all
    assert(needed(&f, &count) == -ENOEXEC);
}

static void test_dynamic_section_outside_the_file(void)
{
    file_t f;
    make_elf(&f, true);
    set_phdr(&f, 1, PT_DYNAMIC, 1020, VADDR + 1020, 64);
    int count;
    assert(needed(&f, &count) == -ENOEXEC);
}

static void test_not_an_elf(void)
{
    file_t f;
    make_elf(&f, true);
    f.bytes[1] = 'X';
    int count;
    assert(needed(&f, &count) == -ENOEXEC);
}

int main(void)
{
    test_no_dynamic_section();
    test_no_needed_entry();
    test_three_names_in_order();
    test_name_past_the_string_table();
    test_name_too_long();
    test_too_many_names();
    test_string_table_outside_every_segment();
    test_dynamic_section_outside_the_file();
    test_not_an_elf();
    printf("loader_needed: all tests passed\n");
    return 0;
}
