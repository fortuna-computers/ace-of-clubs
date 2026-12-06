// The ROM disk, private to the fs module. fs_mount_rom() is in fs.h.
#pragma once

#include <stdbool.h>

#include "fs.h"

// /rom's entry for fs_mounts(). false: /rom is not mounted.
bool fs_rom_info(fs_mount_t *out);
