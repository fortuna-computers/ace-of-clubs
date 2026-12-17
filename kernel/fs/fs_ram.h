// The RAM drive /tmp, private to the fs module (public calls are in fs.h).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "fs.h"

// Fill out with /tmp's mount entry (size and free space included). False if
// there is no RAM drive.
bool fs_ram_info(fs_mount_t *out);

// Like fs_fat_drive_path() (fs_fat.h), for /tmp.
bool fs_ram_drive_path(const char *full, char *out, size_t size);
