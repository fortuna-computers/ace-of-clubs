// The shared libraries an ELF file names: the DT_NEEDED entries of its
// dynamic section, in order (16.58). Plain C, no ESP-IDF, host-tested.
#pragma once

#include <stddef.h>

#include "loader_stack.h"   // loader_read_fn

// Most libraries one file may name, and the longest name, with its NUL.
#define LOADER_NEEDED_MAX      8
#define LOADER_NEEDED_NAME_MAX 64

// The names the ELF file (file_size bytes, read through read) needs, into
// names[0..*count-1]; *count is 0 for a file with no dynamic section or no
// DT_NEEDED entry. Returns 0, -ENOEXEC when the file is not a 32-bit
// little-endian ELF, its tables do not fit in it, its string table is in no
// loaded segment, a name runs past the string table or is too long, or it
// names more than LOADER_NEEDED_MAX; or read's error.
int loader_elf_needed(loader_read_fn read, void *ctx, size_t file_size,
                      char names[LOADER_NEEDED_MAX][LOADER_NEEDED_NAME_MAX], int *count);
