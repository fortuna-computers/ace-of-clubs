// Host unit tests for reading a program's declared stack size
// (loader_stack.c). Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loader_stack.h"

#define PT_LOAD      1u
#define PT_GNU_STACK 0x6474e551u

// An ELF file in memory: header, then program headers from offset 52.
typedef struct {
    uint8_t bytes[512];
    size_t size;
    int fail_at;   // read at this offset fails with -EIO; -1: never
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

// A header with phnum program headers of phentsize bytes each, all PT_LOAD.
static void make_elf(file_t *f, uint32_t phnum, uint32_t phentsize)
{
    memset(f, 0, sizeof *f);
    f->fail_at = -1;
    memcpy(f->bytes, "\x7f" "ELF" "\x01\x01\x01", 7);
    put32(f->bytes + 28, 52);
    put16(f->bytes + 42, phentsize);
    put16(f->bytes + 44, phnum);
    for (uint32_t i = 0; i < phnum; i++)
        put32(f->bytes + 52 + i * phentsize, PT_LOAD);
    f->size = 52 + phnum * phentsize;
}

static void set_phdr(file_t *f, uint32_t index, uint32_t phentsize, uint32_t type, uint32_t memsz)
{
    uint8_t *p = f->bytes + 52 + index * phentsize;
    put32(p, type);
    put32(p + 20, memsz);
}

static int read_file(void *ctx, size_t offset, void *buf, size_t len)
{
    file_t *f = ctx;
    if (f->fail_at >= 0 && offset == (size_t)f->fail_at)
        return -EIO;
    assert(offset + len <= f->size);
    memcpy(buf, f->bytes + offset, len);
    return 0;
}

static int stack_size(file_t *f, size_t *size)
{
    return loader_elf_stack_size(read_file, f, f->size, size);
}

static void test_declared_size_is_found(void)
{
    file_t f;
    make_elf(&f, 3, 32);
    set_phdr(&f, 2, 32, PT_GNU_STACK, 65536);
    size_t size = 1;
    assert(stack_size(&f, &size) == 0 && size == 65536);
}

static void test_no_declaration_gives_zero(void)
{
    file_t f;
    make_elf(&f, 2, 32);                 // only PT_LOAD
    size_t size = 1;
    assert(stack_size(&f, &size) == 0 && size == 0);

    make_elf(&f, 0, 32);                 // no program headers at all
    size = 1;
    assert(stack_size(&f, &size) == 0 && size == 0);

    make_elf(&f, 1, 32);                 // PT_GNU_STACK without a size
    set_phdr(&f, 0, 32, PT_GNU_STACK, 0);
    size = 1;
    assert(stack_size(&f, &size) == 0 && size == 0);
}

static void test_larger_entries_are_stepped_over(void)
{
    file_t f;
    make_elf(&f, 2, 40);
    set_phdr(&f, 1, 40, PT_GNU_STACK, 12288);
    size_t size;
    assert(stack_size(&f, &size) == 0 && size == 12288);
}

static void test_not_a_32_bit_little_endian_elf(void)
{
    file_t f;
    size_t size = 1;
    make_elf(&f, 1, 32);
    f.bytes[1] = 'X';                    // bad magic
    assert(stack_size(&f, &size) == -ENOEXEC && size == 0);

    make_elf(&f, 1, 32);
    f.bytes[4] = 2;                      // ELFCLASS64
    assert(stack_size(&f, &size) == -ENOEXEC);

    make_elf(&f, 1, 32);
    f.bytes[5] = 2;                      // big-endian
    assert(stack_size(&f, &size) == -ENOEXEC);

    make_elf(&f, 0, 32);
    f.size = 20;                         // shorter than a header
    assert(stack_size(&f, &size) == -ENOEXEC);
}

static void test_table_outside_the_file(void)
{
    file_t f;
    size_t size;
    make_elf(&f, 2, 32);
    f.size -= 1;                         // last entry cut short
    assert(stack_size(&f, &size) == -ENOEXEC);

    make_elf(&f, 1, 32);
    put32(f.bytes + 28, 0xfffffff0u);    // offset past the end
    assert(stack_size(&f, &size) == -ENOEXEC);

    make_elf(&f, 1, 16);                 // entries too small to be Elf32_Phdr
    assert(stack_size(&f, &size) == -ENOEXEC);

    make_elf(&f, 0, 32);
    put16(f.bytes + 44, 0xffff);         // count overflowing the file
    assert(stack_size(&f, &size) == -ENOEXEC);
}

static void test_read_errors_pass_through(void)
{
    file_t f;
    size_t size;
    make_elf(&f, 2, 32);
    f.fail_at = 0;
    assert(stack_size(&f, &size) == -EIO);
    f.fail_at = 52 + 32;                 // the second program header
    assert(stack_size(&f, &size) == -EIO);
}

int main(void)
{
    test_declared_size_is_found();
    test_no_declaration_gives_zero();
    test_larger_entries_are_stepped_over();
    test_not_a_32_bit_little_endian_elf();
    test_table_outside_the_file();
    test_read_errors_pass_through();
    printf("loader_stack: all tests passed\n");
    return 0;
}
