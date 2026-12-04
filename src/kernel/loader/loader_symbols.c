#include "loader_symbols.h"

#include <string.h>

const void *loader_symbol_find(const loader_symbol_t *table, size_t count, const char *name)
{
    for (size_t i = 0; i < count; i++)
        if (strcmp(table[i].name, name) == 0)
            return table[i].address;
    return NULL;
}
