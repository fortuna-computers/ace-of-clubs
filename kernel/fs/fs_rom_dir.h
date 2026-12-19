// The ROM disk's file table: lookup and reads. Plain C, no ESP-IDF,
// host-tested.
//
// /sys is fixed at build time: main/rom.cmake packs the programs/ folder into
// a flash image (kernel/tools/mkrom.py writes it, fs_rom_image_header/files
// below read it; the format is in doc/internals/filesystems.md). A file in a directory has the directory in its
// name ("test/hello"); directories exist only through the names of their
// files, one level deep.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FS_ROM_NAME_MAX 31   // longest file name; the build fails on longer ones

typedef struct {
    const char *name;        // "README", "test/hello.txt"
    const uint8_t *data;     // the stored bytes: plain, or zlib data if compressed
    uint32_t size;           // bytes of the file itself (after inflating)
    uint32_t stored;         // bytes in the image (== size unless compressed)
    bool compressed;         // data must be inflated before use (fs_rom_read cannot)
    bool exec;               // a program: starts with "\x7fELF" or "#!" (flag set by mkrom.py)
} fs_rom_file_t;

#define FS_ROM_IMAGE_FORMAT 2
#define FS_ROM_HEADER_SIZE  48

typedef struct {
    uint32_t api;          // ACE_API_VERSION of the programs
    uint32_t count;        // files
    uint32_t image_size;   // bytes
    char built[24];        // "2026-12-14 15:42", NUL-terminated
} fs_rom_header_t;

// Check the header at img (len bytes readable, at least FS_ROM_HEADER_SIZE):
// magic, format, api == kernel_api, image_size >= header + table. On false,
// err holds the reason ("no ROM image (blank partition)" when the magic bytes
// are all 0xFF, "not a ROM image", "image format 2, kernel reads 1",
// "image built for API 2, kernel has API 1").
bool fs_rom_image_header(const void *img, size_t len, uint32_t kernel_api,
                         fs_rom_header_t *out, char *err, size_t errlen);

// Check the table of a header-checked image (len >= h->image_size) and fill
// files[h->count] with pointers into img. On false, err names the entry
// ("entry 17: data past the end", "entry 3: name not terminated",
// "entry 5: names out of order", "entry 2: stored size differs",
// "entry 4: unknown flags 0x4").
bool fs_rom_image_files(const void *img, size_t len, const fs_rom_header_t *h,
                        fs_rom_file_t *files, char *err, size_t errlen);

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

// Copy up to len bytes of the plain file f (not f->compressed), starting at
// offset, into dst. Returns the bytes copied: 0 at or past the end.
size_t fs_rom_read(const fs_rom_file_t *f, uint64_t offset, void *dst, size_t len);

// Sum of the file sizes: the disk's size.
uint64_t fs_rom_total_size(const fs_rom_file_t *files, size_t count);
