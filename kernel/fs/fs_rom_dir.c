#include "fs_rom_dir.h"

#include <stdio.h>
#include <string.h>

#define TABLE_ENTRY 20   // name_off, data_off, size, stored, flags
#define FLAG_COMPRESSED 1
#define FLAG_EXEC       2

static uint32_t get32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);   // the image is little-endian, like the CPUs we run on
    return v;
}

bool fs_rom_image_header(const void *img, size_t len, uint32_t kernel_api,
                         fs_rom_header_t *out, char *err, size_t errlen)
{
    const uint8_t *p = img;
    if (len < FS_ROM_HEADER_SIZE) {
        snprintf(err, errlen, "image too short (%u bytes)", (unsigned)len);
        return false;
    }
    if (memcmp(p, "AROM", 4) != 0) {
        bool blank = p[0] == 0xFF && p[1] == 0xFF && p[2] == 0xFF && p[3] == 0xFF;
        snprintf(err, errlen, blank ? "no ROM image (blank partition)" : "not a ROM image");
        return false;
    }
    uint32_t format = get32(p + 4), api = get32(p + 8);
    if (format != FS_ROM_IMAGE_FORMAT) {
        snprintf(err, errlen, "image format %u, kernel reads %u", (unsigned)format,
                 FS_ROM_IMAGE_FORMAT);
        return false;
    }
    if (api != kernel_api) {
        snprintf(err, errlen, "image built for API %u, kernel has API %u", (unsigned)api,
                 (unsigned)kernel_api);
        return false;
    }
    uint32_t count = get32(p + 12), size = get32(p + 16);
    if ((uint64_t)size > len || (uint64_t)size < FS_ROM_HEADER_SIZE + (uint64_t)count * TABLE_ENTRY) {
        snprintf(err, errlen, "image size %u does not fit %u files in %u bytes", (unsigned)size,
                 (unsigned)count, (unsigned)len);
        return false;
    }
    out->api = api;
    out->count = count;
    out->image_size = size;
    memcpy(out->built, p + 20, sizeof out->built);
    out->built[sizeof out->built - 1] = '\0';
    return true;
}

bool fs_rom_image_files(const void *img, size_t len, const fs_rom_header_t *h,
                        fs_rom_file_t *files, char *err, size_t errlen)
{
    const uint8_t *p = img;
    if (len < h->image_size) {
        snprintf(err, errlen, "image truncated");
        return false;
    }
    uint32_t strings = FS_ROM_HEADER_SIZE + h->count * TABLE_ENTRY;   // header checked: no overflow
    for (uint32_t i = 0; i < h->count; i++) {
        const uint8_t *e = p + FS_ROM_HEADER_SIZE + (size_t)i * TABLE_ENTRY;
        uint32_t name_off = get32(e), data_off = get32(e + 4), size = get32(e + 8);
        uint32_t stored = get32(e + 12), flags = get32(e + 16);
        if (name_off < strings || name_off >= h->image_size) {
            snprintf(err, errlen, "entry %u: name outside the image", (unsigned)i);
            return false;
        }
        const char *name = (const char *)p + name_off;
        if (memchr(name, '\0', h->image_size - name_off) == NULL) {
            snprintf(err, errlen, "entry %u: name not terminated", (unsigned)i);
            return false;
        }
        if (name[0] == '\0') {
            snprintf(err, errlen, "entry %u: empty name", (unsigned)i);
            return false;
        }
        if ((uint64_t)data_off + stored > h->image_size) {
            snprintf(err, errlen, "entry %u: data past the end", (unsigned)i);
            return false;
        }
        if (flags & ~(uint32_t)(FLAG_COMPRESSED | FLAG_EXEC)) {
            snprintf(err, errlen, "entry %u: unknown flags 0x%x", (unsigned)i, (unsigned)flags);
            return false;
        }
        if (!(flags & FLAG_COMPRESSED) && stored != size) {
            snprintf(err, errlen, "entry %u: stored size differs", (unsigned)i);
            return false;
        }
        if (i > 0 && strcmp(files[i - 1].name, name) >= 0) {
            snprintf(err, errlen, "entry %u: names out of order", (unsigned)i);
            return false;
        }
        files[i].name = name;
        files[i].data = p + data_off;
        files[i].size = size;
        files[i].stored = stored;
        files[i].compressed = flags & FLAG_COMPRESSED;
        files[i].exec = flags & FLAG_EXEC;
    }
    return true;
}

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
