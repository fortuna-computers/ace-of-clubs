// The ROM disk, private to the fs module. fs_mount_rom() is in fs.h.
#pragma once

#include <stdbool.h>
#include <sys/types.h>

#include "fs.h"

// /sys's entry for fs_mounts(). false: /sys is not mounted.
bool fs_rom_info(fs_mount_t *out);

// The permission bits of the file at path inside /sys ("/sh/ls"): 0555 for a
// program, 0444 for the rest. -ENOTSUP for a folder or /sys not mounted,
// -ENOENT for no such file.
int fs_rom_file_mode(const char *path, mode_t *mode);
