// The SD card's FAT mounts as FatFs sees them, private to the fs module.
#pragma once

#include <stdbool.h>
#include <stddef.h>

// The FatFs path of full ("/sd2/bin/x" -> "1:/bin/x"; the volume's root
// "/sd" -> "0:") in out. False if no FAT mount holds full, or out is too short.
bool fs_fat_drive_path(const char *full, char *out, size_t size);
