// Partition tables: finding the FAT volumes on a disk and writing a new
// MBR. Plain C, no ESP-IDF, host-tested.
//
// An MBR is sector 0 of the disk: boot code, then four 16-byte partition
// entries (slots 1-4) at offset 446, then the bytes 55 AA. A disk without an
// MBR ("superfloppy") has a FAT boot sector at sector 0 instead, which also
// ends in 55 AA.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FS_MBR_SECTOR_SIZE 512
#define FS_MBR_SLOTS       4

// Where fs_mbr_build starts the partition: 4 MiB, the erase-block boundary
// SD cards are tuned for (what the SD Association's formatter uses).
#define FS_MBR_ALIGN 8192u

typedef struct {
    uint8_t slot;        // 1-4, or 0 for a disk with no MBR
    uint8_t type;        // partition type byte (0 when there is no MBR)
    uint32_t start;      // first sector
    uint32_t count;      // sectors
    const char *skip;    // NULL: a FAT volume to mount; else why it is not one
} fs_mbr_volume_t;

// Read sector 0 of a disk with disk_sectors sectors.
// - FAT boot sector (no MBR): fills out[0] with the whole disk, returns 1.
// - MBR: fills out[0..3] with slots 1-4 in order, returns 4. A slot that
//   is empty, not FAT or runs past the end of the disk has `skip` set.
// - Neither (no 55 AA): returns -1.
int fs_mbr_find_volumes(const uint8_t sector[FS_MBR_SECTOR_SIZE], uint32_t disk_sectors,
                        fs_mbr_volume_t out[FS_MBR_SLOTS]);

// Fill sector with an MBR holding one FAT32 partition (type 0C) in slot 1,
// from FS_MBR_ALIGN to the end of the disk. False if the disk has no room
// for it (FS_MBR_ALIGN sectors or fewer).
bool fs_mbr_build(uint8_t sector[FS_MBR_SECTOR_SIZE], uint32_t disk_sectors);
