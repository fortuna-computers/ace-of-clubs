// File system: mounts the SD card's FAT partitions into ESP-IDF's VFS.
//
// After fs_mount_sd(), files are reached with the standard C functions on
// Unix-style paths: fopen("/sd/games/tetris", "rb"), opendir("/sd2"). The
// first FAT partition is /sd, further ones /sd2, /sd3... in partition-table
// order; a card with no partition table is one volume, /sd. Mounts are
// read-only for now. See doc/modules/kernel/filesystem.md.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define FS_MOUNT_MAX 4   // FAT partitions on one card (MBR slots)

typedef struct {
    char path[8];        // "/sd", "/sd2"...
    uint8_t slot;        // MBR slot 1-4, 0 = card has no MBR
    const char *type;    // "FAT12", "FAT16", "FAT32"
    uint64_t size;       // bytes
    bool read_only;
} fs_mount_t;

// One entry of the card's partition table.
typedef struct {
    uint8_t slot;        // MBR slot 1-4, 0 = card has no MBR (one volume)
    uint8_t type;        // partition type byte, e.g. 0C = FAT32 (0 with no MBR)
    uint32_t start;      // first sector
    uint32_t count;      // sectors
    const char *skip;    // NULL: a FAT partition fs mounts; else why it does not
                         // ("empty", "not FAT", "outside the disk")
} fs_partition_t;

// Read the card's partition table into out[] and set *count: 4 entries
// (slots 1-4, empty ones included) for an MBR, 1 for a card with no MBR.
// Starts the card if nothing is mounted. ESP_ERR_NOT_FOUND: no card.
// ESP_ERR_NOT_SUPPORTED: sector 0 is neither an MBR nor a FAT boot sector.
esp_err_t fs_partitions(fs_partition_t out[FS_MOUNT_MAX], size_t *count);

// Start the card, read its partition table and mount every FAT partition.
// ESP_ERR_NOT_FOUND: no card in the slot. ESP_ERR_INVALID_STATE: already
// mounted. ESP_ERR_NOT_SUPPORTED: the card has no FAT partition. Partitions
// that fail to mount are logged and skipped; their name stays unused.
esp_err_t fs_mount_sd(void);

// Unmount all SD partitions, so the card can be removed. Files still open
// on them become invalid.
void fs_unmount_sd(void);

// Unmount the card, then erase it: a new MBR with one FAT32 partition over
// the whole card. Does not mount it again. ESP_ERR_NOT_FOUND: no card.
// ESP_ERR_INVALID_SIZE: the card is too small for FAT32.
esp_err_t fs_format_sd(void);

// What is mounted now: fills out[] (up to max entries) in path order and
// returns the count.
size_t fs_mounts(fs_mount_t *out, size_t max);
