// SD card driver: the card as a block device, an array of 512-byte sectors.
//
// The card sits on SPI3 (pins in .claude/modules/kernel/drivers.md). The board
// boots without a card: sd_init() only sets up the bus, and sd_start()
// talks to the card when someone needs it (kshell's `sd`, the fs module).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define SD_SECTOR_SIZE 512

typedef struct {
    const char *type;        // "SDSC", "SDHC/SDXC"
    uint32_t sector_count;   // capacity = sector_count * SD_SECTOR_SIZE
    uint32_t freq_khz;       // bus clock in use
    uint8_t  manufacturer;   // from the card's CID register
    char     oem[3];         // 2 chars + NUL
    char     name[6];        // 5 chars + NUL, e.g. "SD32G"
    uint8_t  revision;       // product revision, BCD (0x10 = 1.0)
    uint32_t serial;
    uint16_t year;           // manufacture date
    uint8_t  month;
} sd_info_t;

// Set up SPI3 and the card-detect pin. Call once at boot. Does not touch
// the card.
esp_err_t sd_init(void);

// Is a card in the slot? (reads card detect, GPIO 17)
bool sd_present(void);

// Power up and identify the card. Call again after a card swap.
// ESP_ERR_NOT_FOUND if the slot is empty.
esp_err_t sd_start(void);

// Info about the started card. ESP_ERR_INVALID_STATE if not started.
esp_err_t sd_info(sd_info_t *info);

// Read count sectors, starting at sector, into buf (count * SD_SECTOR_SIZE
// bytes). ESP_ERR_INVALID_STATE if not started, ESP_ERR_INVALID_SIZE if the
// sectors run past the end of the card.
esp_err_t sd_read(uint32_t sector, void *buf, size_t count);

// Write count sectors from buf, starting at sector. Same errors as sd_read.
esp_err_t sd_write(uint32_t sector, const void *buf, size_t count);
