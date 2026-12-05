// The stack size a program declares in its ELF file: the p_memsz of its
// PT_GNU_STACK program header, which GNU ld writes for -z stack-size=N.
// Plain C, no ESP-IDF, host-tested.
#pragma once

#include <stddef.h>

// Reads len bytes at offset into buf: 0, or -errno.
typedef int (*loader_read_fn)(void *ctx, size_t offset, void *buf, size_t len);

// The stack size the ELF file (file_size bytes, read through read) declares,
// in *size; 0 when it declares none. Returns 0, -ENOEXEC when the file is
// not a 32-bit little-endian ELF or its program header table does not fit
// in it, or read's error.
int loader_elf_stack_size(loader_read_fn read, void *ctx, size_t file_size, size_t *size);
