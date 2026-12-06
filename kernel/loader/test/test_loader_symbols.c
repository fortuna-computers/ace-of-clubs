// Host unit tests for the loader's symbol lookup (loader_symbols.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

#include "loader_symbols.h"

static int kernel_exit, kernel_printf;

static const loader_symbol_t table[] = {
    { "printf", &kernel_printf },
    { "exit", &kernel_exit },   // an override: the name differs from the kernel's
};

static void test_found_by_exact_name(void)
{
    assert(loader_symbol_find(table, 2, "printf") == &kernel_printf);
    assert(loader_symbol_find(table, 2, "exit") == &kernel_exit);
}

static void test_missing_names(void)
{
    assert(loader_symbol_find(table, 2, "getenv") == NULL);
    assert(loader_symbol_find(table, 2, "print") == NULL);     // a prefix is no match
    assert(loader_symbol_find(table, 2, "printf_") == NULL);
    assert(loader_symbol_find(table, 2, "") == NULL);
    assert(loader_symbol_find(table, 0, "printf") == NULL);    // empty table
}

int main(void)
{
    test_found_by_exact_name();
    test_missing_names();
    printf("loader_symbols: all tests passed\n");
    return 0;
}
