// Partition tables, see fs_mbr.h.
#include "fs_mbr.h"

#include <stddef.h>
#include <string.h>

#define SIGNATURE_OFFSET 510
#define TABLE_OFFSET     446
#define ENTRY_SIZE       16
#define ENTRY_TYPE       4
#define ENTRY_START      8
#define ENTRY_COUNT      12

// Partition types FatFs can mount (exFAT is off in our FatFs build).
static const uint8_t fat_types[] = {
    0x01,   // FAT12
    0x04,   // FAT16, under 32 MiB
    0x06,   // FAT16
    0x0B,   // FAT32, CHS
    0x0C,   // FAT32, LBA
    0x0E,   // FAT16, LBA
};

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static bool is_power_of_two(unsigned n)
{
    return n != 0 && (n & (n - 1)) == 0;
}

// A FAT boot sector starts with a jump (EB xx 90 or E9 xx xx) and has a
// sane BIOS Parameter Block. An MBR's boot code may also start with a
// jump, but its bytes 11-16 are not a valid BPB.
static bool is_fat_boot_sector(const uint8_t *s)
{
    bool jump = (s[0] == 0xEB && s[2] == 0x90) || s[0] == 0xE9;
    unsigned bytes_per_sector = get16(s + 11);
    unsigned sectors_per_cluster = s[13];
    unsigned fats = s[16];
    return jump && bytes_per_sector >= 512 && bytes_per_sector <= 4096 &&
           is_power_of_two(bytes_per_sector) && is_power_of_two(sectors_per_cluster) &&
           (fats == 1 || fats == 2);
}

static bool is_fat_type(uint8_t type)
{
    for (size_t i = 0; i < sizeof fat_types; i++)
        if (fat_types[i] == type)
            return true;
    return false;
}

int fs_mbr_find_volumes(const uint8_t sector[FS_MBR_SECTOR_SIZE], uint32_t disk_sectors,
                        fs_mbr_volume_t out[FS_MBR_SLOTS])
{
    if (sector[SIGNATURE_OFFSET] != 0x55 || sector[SIGNATURE_OFFSET + 1] != 0xAA)
        return -1;

    if (is_fat_boot_sector(sector)) {
        out[0] = (fs_mbr_volume_t){ .slot = 0, .start = 0, .count = disk_sectors };
        return 1;
    }

    for (int i = 0; i < FS_MBR_SLOTS; i++) {
        const uint8_t *entry = sector + TABLE_OFFSET + i * ENTRY_SIZE;
        fs_mbr_volume_t *v = &out[i];
        *v = (fs_mbr_volume_t){
            .slot = (uint8_t)(i + 1),
            .type = entry[ENTRY_TYPE],
            .start = get32(entry + ENTRY_START),
            .count = get32(entry + ENTRY_COUNT),
        };
        if (v->type == 0 || v->count == 0)
            v->skip = "empty";
        else if (!is_fat_type(v->type))
            v->skip = "not FAT";
        else if (v->start == 0 || v->start >= disk_sectors || v->count > disk_sectors - v->start)
            v->skip = "outside the disk";
    }
    return FS_MBR_SLOTS;
}

bool fs_mbr_build(uint8_t sector[FS_MBR_SECTOR_SIZE], uint32_t disk_sectors)
{
    if (disk_sectors <= FS_MBR_ALIGN)
        return false;

    memset(sector, 0, FS_MBR_SECTOR_SIZE);
    uint8_t *entry = sector + TABLE_OFFSET;
    // CHS start and end FE FF FF: "use the LBA fields", the usual value
    // for disks past the 8 GB CHS limit.
    entry[1] = 0xFE; entry[2] = 0xFF; entry[3] = 0xFF;
    entry[ENTRY_TYPE] = 0x0C;
    entry[5] = 0xFE; entry[6] = 0xFF; entry[7] = 0xFF;
    put32(entry + ENTRY_START, FS_MBR_ALIGN);
    put32(entry + ENTRY_COUNT, disk_sectors - FS_MBR_ALIGN);
    sector[SIGNATURE_OFFSET] = 0x55;
    sector[SIGNATURE_OFFSET + 1] = 0xAA;
    return true;
}
