#include "fs_rom_dir.h"

#include <string.h>

bool fs_rom_is_root(const char *path)
{
    return strcmp(path, "") == 0 || strcmp(path, "/") == 0;
}

const fs_rom_file_t *fs_rom_find(const fs_rom_file_t *files, size_t count, const char *path)
{
    if (path[0] != '/')
        return NULL;
    const char *name = path + 1;
    for (size_t i = 0; i < count; i++)
        if (strcmp(files[i].name, name) == 0)
            return &files[i];
    return NULL;
}

size_t fs_rom_read(const fs_rom_file_t *f, uint64_t offset, void *dst, size_t len)
{
    if (offset >= f->size)
        return 0;
    size_t left = (size_t)(f->size - offset);
    if (len > left)
        len = left;
    memcpy(dst, f->data + offset, len);
    return len;
}

uint64_t fs_rom_total_size(const fs_rom_file_t *files, size_t count)
{
    uint64_t total = 0;
    for (size_t i = 0; i < count; i++)
        total += files[i].size;
    return total;
}
