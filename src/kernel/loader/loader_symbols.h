// The table of symbols programs may use, generated from symbols.txt, and
// its lookup. Plain C, no ESP-IDF, host-tested.
#pragma once

#include <stddef.h>

typedef struct {
    const char *name;      // the name a program uses: "printf"
    const void *address;   // what it means in the kernel
} loader_symbol_t;

// The generated table (build/.../loader_symbols.c).
extern const loader_symbol_t loader_symbols[];
extern const size_t loader_symbol_count;

// The address of name in table, or NULL when it is not there.
const void *loader_symbol_find(const loader_symbol_t *table, size_t count, const char *name);
