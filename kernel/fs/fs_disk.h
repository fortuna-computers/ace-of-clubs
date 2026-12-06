// FatFs disk I/O on the SD card. Each FatFs physical drive is a window of
// the card: one partition, or the whole card while formatting. FatFs sees
// the window as a disk that starts at sector 0, so it needs no partition
// lookup of its own.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Make FatFs drive pdrv the card's sectors [start, start + count).
// A read-only window reports itself write-protected, so FatFs refuses
// every write on it.
void fs_disk_attach(uint8_t pdrv, uint32_t start, uint32_t count, bool writable);

// Release drive pdrv.
void fs_disk_detach(uint8_t pdrv);
