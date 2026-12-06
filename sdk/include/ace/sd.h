// Ace of Clubs: the SD card as raw 512-byte sectors, below the file
// system (<ace/fs.h>). Every call returns -1 and sets errno on failure.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACE_SD_SECTOR_SIZE 512

typedef struct {
    char type[12];           // "SDSC", "SDHC/SDXC"
    uint32_t sector_count;   // capacity = sector_count * ACE_SD_SECTOR_SIZE
    uint32_t freq_khz;       // bus clock in use
    int manufacturer;        // from the card's CID register
    char oem[3];             // 2 chars + NUL
    char name[6];            // 5 chars + NUL, e.g. "SD32G"
    int revision;            // product revision, BCD (0x10 = 1.0)
    uint32_t serial;
    int year;                // manufacture date
    int month;
} ace_sd_info_t;

// Is a card in the slot? (the card-detect switch)
bool ace_sd_present(void);

// The card's identity and size. Starts the card if it isn't yet.
// ENODEV: no card. EIO: card error.
int ace_sd_info(ace_sd_info_t *info);

// Read count sectors, from sector on, into buf (count * 512 bytes). Starts
// the card if it isn't yet. Allowed while the card is mounted.
// ENODEV: no card. EINVAL: past the end of the card. EIO: card error.
int ace_sd_read(uint32_t sector, void *buf, size_t count);

// Write count sectors from buf, from sector on. Only while nothing on the
// card is mounted (ace_fs_eject first): the file system caches what it
// read, so writing under it would corrupt the card. EBUSY: mounted; the
// rest as ace_sd_read.
int ace_sd_write(uint32_t sector, const void *buf, size_t count);
