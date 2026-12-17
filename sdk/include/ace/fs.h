// Ace of Clubs: mounting the SD card. These act on the whole machine:
// ejecting or formatting the card closes files other programs have open.
// Every call returns -1 and sets errno on failure.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// A mounted volume.
typedef struct {
    char path[8];        // "/sys", "/sd", "/sd2"...
    int slot;            // MBR slot 1-4; 0: card with no MBR; -1: not on the card (/sys)
    char type[8];        // "FAT12", "FAT16", "FAT32", "ROM"
    uint64_t size;       // bytes
    uint64_t free;       // bytes free (0 for /sys)
    bool read_only;
} ace_mount_t;

// One entry of the card's partition table.
#define ACE_PARTITION_MAX 4
typedef struct {
    int slot;            // MBR slot 1-4; 0: card with no MBR (one volume)
    int type;            // partition type byte, e.g. 0x0C = FAT32 (0 with no MBR)
    uint32_t start;      // first sector
    uint32_t count;      // sectors
    char skip[24];       // "": a FAT partition that mounts; else why not
                         // ("empty", "not FAT", "outside the disk")
} ace_partition_t;

// Fill out[] with up to max mounted volumes (/sys included, / not) in path
// order; returns how many.
int ace_fs_mounts(ace_mount_t *out, int max);

// Start the card and mount every FAT partition (/sd, /sd2...). ENODEV: no
// card. EBUSY: already mounted. EINVAL: no FAT partition. EIO: card error.
int ace_fs_mount(void);

// Unmount the card so it can be removed. EBUSY: files are open on it
// (ace_fs_open_files), unless force: then they are closed first, and their
// owners' handles stop working. Nothing mounted: success.
int ace_fs_eject(bool force);

// How many files are open on the card's volumes, by any process.
int ace_fs_open_files(void);

// Erase the card: unmount it (closing open files, as a forced eject), then
// write a new MBR with one FAT32 partition over the whole card. Does not
// mount it again. ENODEV: no card. ENOSPC: too small for FAT32. EIO.
int ace_fs_format(void);

// Read the card's partition table into out[] (up to max entries) and return
// how many: 4 for an MBR (empty slots included), 1 for a card with no MBR.
// ENODEV: no card. EINVAL: sector 0 is neither an MBR nor a FAT boot sector.
int ace_fs_partitions(ace_partition_t *out, int max);

// Create the RAM drive: take `bytes` of PSRAM (rounded up to 4 KB), format
// it as FAT and mount it at /tmp. Its files are lost on delete or reset.
// EEXIST: already there. ENOMEM: not enough PSRAM. EINVAL: size under
// 64 KB or over 4 MB.
int ace_fs_ram_create(uint32_t bytes);

// Unmount /tmp and free its memory. EBUSY: files are open on it, unless
// force (as ace_fs_eject). Not there: success.
int ace_fs_ram_delete(bool force);
