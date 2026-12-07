// The ROM disk, private to the fs module. fs_mount_rom() is in fs.h.
#pragma once

#include <stdbool.h>

#include "fs.h"

// /sys's entry for fs_mounts(). false: /sys is not mounted.
bool fs_rom_info(fs_mount_t *out);
