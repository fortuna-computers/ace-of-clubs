// The ROM disk's file table: lookup and reads. Plain C, no ESP-IDF,
// host-tested.
//
// /bin is fixed at build time: main/rom.cmake packs every file of the programs/
// folder into the firmware as const data (which stays in flash, mapped by the
// MMU) and generates the table fs_rom_files[]. A file in a directory has the
// directory in its name ("test/hello"); directories exist only through the
// names of their files, one level deep.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FS_ROM_NAME_MAX 31   // longest file name; the build fails on longer ones

typedef struct {
    const char *name;        // "README", "test/hello.txt"
    const uint8_t *data;
    uint32_t size;           // bytes
} fs_rom_file_t;

// The generated table (build/.../fs_rom_files.c).
extern const fs_rom_file_t fs_rom_files[];
extern const size_t fs_rom_file_count;

// Whether path, as the VFS passes it ("" or "/"), is the disk's root.
bool fs_rom_is_root(const char *path);

// The file at path ("/hello.txt"), or NULL.
const fs_rom_file_t *fs_rom_find(const fs_rom_file_t *files, size_t count, const char *path);

// Whether path ("/test") is a directory: some file's name starts with "test/".
// The root is not (see fs_rom_is_root).
bool fs_rom_is_dir(const fs_rom_file_t *files, size_t count, const char *path);

// Next entry of directory dir (the root: "" or "/"; else "/test"), starting
// at *cursor (0 for the first). On true, name holds the entry's name and
// *file the file, or NULL for a subdirectory (listed once); *cursor moves on.
// False at the end, or if dir is not a directory.
bool fs_rom_dir_next(const fs_rom_file_t *files, size_t count, const char *dir, size_t *cursor,
                     char name[FS_ROM_NAME_MAX + 1], const fs_rom_file_t **file);

// Copy up to len bytes of file f, starting at offset, into dst. Returns the
// bytes copied: 0 at or past the end.
size_t fs_rom_read(const fs_rom_file_t *f, uint64_t offset, void *dst, size_t len);

// Sum of the file sizes: the disk's size.
uint64_t fs_rom_total_size(const fs_rom_file_t *files, size_t count);
