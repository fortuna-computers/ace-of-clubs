// The SD card's FAT mounts as FatFs sees them, private to the fs module.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The FatFs path of full ("/sd2/bin/x" -> "1:/bin/x"; the volume's root
// "/sd" -> "0:") in out. False if no FAT mount holds full, or out is too short.
bool fs_fat_drive_path(const char *full, char *out, size_t size);

// Shared by fs.c (the card's partitions) and fs_ram.c (the RAM drive).
#define MAX_OPEN_FILES 16     // per volume; each costs a FatFs FIL (~550 bytes)
#define FORMAT_WORK    16384  // f_mkfs work buffer: bigger writes the FAT faster

// "N:" for FatFs drive number pdrv.
void fs_fat_drive_name(char out[3], uint8_t pdrv);
// "FAT12"/"FAT16"/"FAT32" for a FatFs fs_type, "?" otherwise.
const char *fs_fat_type_name(int fs_type);
// The fds open on the VFS mount at path (fills fds[] up to max); how many, or
// -1 if the fd table could not be read.
int fs_fat_open_fds(const char *path, int *fds, size_t max);
// Close every file still open on the mount at path, so FatFs writes what it holds.
void fs_fat_close_files(const char *path);
