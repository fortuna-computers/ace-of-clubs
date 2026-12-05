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

// The names under directory dir ("" or "/test") start with this prefix.
// Returns its length, or -1 if dir is not a directory path.
static int dir_prefix(const char *dir, char prefix[FS_ROM_NAME_MAX * 2 + 2])
{
    if (fs_rom_is_root(dir))
        return 0;
    size_t len = strlen(dir);
    if (dir[0] != '/' || len > FS_ROM_NAME_MAX * 2)
        return -1;
    memcpy(prefix, dir + 1, len);   // without the leading '/', NUL included
    prefix[len - 1] = '/';
    prefix[len] = '\0';
    return (int)len;
}

bool fs_rom_is_dir(const fs_rom_file_t *files, size_t count, const char *path)
{
    char prefix[FS_ROM_NAME_MAX * 2 + 2];
    int len = dir_prefix(path, prefix);
    if (len <= 0)
        return false;
    for (size_t i = 0; i < count; i++)
        if (strncmp(files[i].name, prefix, (size_t)len) == 0)
            return true;
    return false;
}

bool fs_rom_dir_next(const fs_rom_file_t *files, size_t count, const char *dir, size_t *cursor,
                     char name[FS_ROM_NAME_MAX + 1], const fs_rom_file_t **file)
{
    char prefix[FS_ROM_NAME_MAX * 2 + 2];
    int plen = dir_prefix(dir, prefix);
    if (plen < 0)
        return false;
    for (size_t i = *cursor; i < count; i++) {
        if (strncmp(files[i].name, prefix, (size_t)plen) != 0)
            continue;
        const char *rest = files[i].name + plen;
        const char *slash = strchr(rest, '/');
        size_t n = slash ? (size_t)(slash - rest) : strlen(rest);
        if (slash) {
            // A subdirectory: report it once, at its first file.
            bool seen = false;
            for (size_t j = 0; j < i && !seen; j++)
                seen = strncmp(files[j].name, files[i].name, (size_t)plen + n + 1) == 0;
            if (seen)
                continue;
        }
        memcpy(name, rest, n);
        name[n] = '\0';
        *file = slash ? NULL : &files[i];
        *cursor = i + 1;
        return true;
    }
    *cursor = count;
    return false;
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
