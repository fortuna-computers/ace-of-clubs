// Host unit tests for the fs module's partition-table code.
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fs_mbr.h"

#define DISK 31116288u   // sectors of a 16 GB card

static uint8_t sector[FS_MBR_SECTOR_SIZE];

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void blank_mbr(void)
{
    memset(sector, 0, sizeof sector);
    sector[510] = 0x55;
    sector[511] = 0xAA;
}

static void set_slot(int slot, uint8_t type, uint32_t start, uint32_t count)
{
    uint8_t *e = sector + 446 + (slot - 1) * 16;
    e[4] = type;
    put32(e + 8, start);
    put32(e + 12, count);
}

// A FAT32 boot sector as mkfs writes it: jump, OEM name, BPB.
static void fat_boot_sector(void)
{
    blank_mbr();
    sector[0] = 0xEB; sector[1] = 0x58; sector[2] = 0x90;
    memcpy(sector + 3, "MSDOS5.0", 8);
    sector[11] = 0x00; sector[12] = 0x02;   // 512 bytes per sector
    sector[13] = 64;                        // sectors per cluster
    sector[16] = 2;                         // FATs
}

static void test_no_signature_is_unknown(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    memset(sector, 0, sizeof sector);
    assert(fs_mbr_find_volumes(sector, DISK, v) == -1);
}

static void test_superfloppy_is_one_volume(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    fat_boot_sector();
    assert(fs_mbr_find_volumes(sector, DISK, v) == 1);
    assert(v[0].slot == 0 && v[0].start == 0 && v[0].count == DISK && v[0].skip == NULL);
}

static void test_mbr_with_one_fat32_partition(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    blank_mbr();
    set_slot(1, 0x0C, 8192, DISK - 8192);
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(v[0].slot == 1 && v[0].type == 0x0C && v[0].start == 8192);
    assert(v[0].count == DISK - 8192 && v[0].skip == NULL);
    for (int i = 1; i < 4; i++) {
        assert(v[i].slot == i + 1);
        assert(strcmp(v[i].skip, "empty") == 0);
    }
}

static void test_all_fat_types_accepted(void)
{
    const uint8_t types[] = { 0x01, 0x04, 0x06, 0x0B, 0x0C, 0x0E };
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    for (size_t i = 0; i < sizeof types; i++) {
        blank_mbr();
        set_slot(1, types[i], 2048, 1000);
        assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
        assert(v[0].skip == NULL);
    }
}

static void test_non_fat_slots_are_skipped(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    blank_mbr();
    set_slot(1, 0x83, 2048, 1000);      // Linux
    set_slot(2, 0x0C, 4096, 1000);
    set_slot(3, 0x07, 8192, 1000);      // exFAT or NTFS: off in our FatFs
    set_slot(4, 0xEE, 1, DISK - 1);     // GPT protective
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(strcmp(v[0].skip, "not FAT") == 0 && v[0].type == 0x83);
    assert(v[1].skip == NULL && v[1].slot == 2);
    assert(strcmp(v[2].skip, "not FAT") == 0);
    assert(strcmp(v[3].skip, "not FAT") == 0);
}

static void test_partitions_outside_the_disk_are_skipped(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    blank_mbr();
    set_slot(1, 0x0C, DISK - 100, 101);      // one sector past the end
    set_slot(2, 0x0C, DISK, 1);              // starts past the end
    set_slot(3, 0x0C, 0, 100);               // overlaps the MBR
    set_slot(4, 0x0C, DISK - 100, 100);      // exactly up to the end: fine
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(strcmp(v[0].skip, "outside the disk") == 0);
    assert(strcmp(v[1].skip, "outside the disk") == 0);
    assert(strcmp(v[2].skip, "outside the disk") == 0);
    assert(v[3].skip == NULL);
}

static void test_zero_size_slot_is_empty(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    blank_mbr();
    set_slot(1, 0x0C, 2048, 0);
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(strcmp(v[0].skip, "empty") == 0);
}

static void test_mbr_boot_code_with_jump_is_still_an_mbr(void)
{
    // GRUB's MBR starts with EB 63 90 but has no valid BPB.
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    blank_mbr();
    sector[0] = 0xEB; sector[1] = 0x63; sector[2] = 0x90;
    set_slot(1, 0x0C, 2048, 1000);
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(v[0].skip == NULL);
}

static void test_build_one_aligned_fat32_partition(void)
{
    fs_mbr_volume_t v[FS_MBR_SLOTS];
    memset(sector, 0xAB, sizeof sector);   // old contents are wiped
    assert(fs_mbr_build(sector, DISK));
    assert(sector[0] == 0);
    assert(fs_mbr_find_volumes(sector, DISK, v) == 4);
    assert(v[0].type == 0x0C && v[0].start == FS_MBR_ALIGN && v[0].count == DISK - FS_MBR_ALIGN);
    assert(v[0].skip == NULL);
    for (int i = 1; i < 4; i++)
        assert(strcmp(v[i].skip, "empty") == 0);
}

static void test_build_refuses_a_tiny_disk(void)
{
    assert(!fs_mbr_build(sector, FS_MBR_ALIGN));
    assert(fs_mbr_build(sector, FS_MBR_ALIGN + 1));
}

int main(void)
{
    test_no_signature_is_unknown();
    test_superfloppy_is_one_volume();
    test_mbr_with_one_fat32_partition();
    test_all_fat_types_accepted();
    test_non_fat_slots_are_skipped();
    test_partitions_outside_the_disk_are_skipped();
    test_zero_size_slot_is_empty();
    test_mbr_boot_code_with_jump_is_still_an_mbr();
    test_build_one_aligned_fat32_partition();
    test_build_refuses_a_tiny_disk();
    printf("fs tests passed\n");
    return 0;
}
