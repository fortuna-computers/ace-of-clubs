# Drivers

Part of the kernel. See [design.md](../../design.md) for the overview (including the hardware table).

| Driver | Connection | Notes |
| --- | --- | --- |
| Fortuna Graphics Card | SPI | Separate project (Raspberry Pi Pico 2). Three video modes (serial terminal, user interface, games). Handles keyboard and mouse and does much of the drawing. Its SPI protocol is documented in that project. |
| SD card | SPI (for now) | FAT, see [file system](filesystem.md). |
| Wi-Fi | Built in | See [networking](networking.md). |
| Audio DAC | I2S | 3.5 mm headphone jack. |
| Real-time clock | Not decided; usually I2C | Keeps time while off (coin cell). |
| External I/O port | Not decided; I2C and/or SPI | Connecting other devices. |

## Pins

Board: ESP32-S3 N16R8 DevKitC-1 style. Off-limits: 26–37 (flash and octal PSRAM), 19/20 (native USB, debug console), 43/44 (UART0, TTY), 0/3/45/46 (strapping), 48 (RGB LED).

| Device | Bus | Pins |
| --- | --- | --- |
| SD card (Adafruit microSD SPI or SDIO breakout) | SPI3, GPIO matrix | CLK 4, MISO/DAT0 5, MOSI/CMD 6, CS/DAT3 7, DAT1 15, DAT2 16, card detect 17 |
| Graphics card | SPI2, IO_MUX (up to 80 MHz) | CS 10, MOSI 11, CLK 12, MISO 13 (reserved, not wired yet) |

DAT1/DAT2 are unused in SPI mode; they are wired so a later switch to 4-bit SDMMC is software only. Card detect (DET) reads high with a card in: the breakout grounds it with no card and pulls it up (4.7 kΩ) with one. The breakout has pull-ups on all card lines.

## SD card driver (`src/kernel/drivers/sd/`)

- The card as a block device: 512-byte sectors read by number. Interface in `src/kernel/drivers/sd.h`: `sd_init()` (SPI3 bus and DET pin, at boot; never touches the card), `sd_present()`, `sd_start()` (power up and identify; call again after a card swap; `ESP_ERR_NOT_FOUND` with no card), `sd_info()` (type, size, CID fields, bus clock), `sd_read(sector, buf, count)`, `sd_write(sector, buf, count)`.
- Built on ESP-IDF's `esp_driver_sdspi` (SD commands over SPI) and `sdmmc` (card init, sector reads). The driver owns the pins, the card's lifetime and the checks: reads and writes before `sd_start()` give `ESP_ERR_INVALID_STATE`, past the end `ESP_ERR_INVALID_SIZE`.
- Bus clock 20 MHz (SD default speed). `sd_write()` is used only by `fs_format_sd()` so far (mounts are read-only).
- Checked on the board with a 16 GB SDHC card.

## Open questions

- [ ] Graphics: who owns the SPI bus in each video mode, and how a game takes it over.
- [ ] Audio: API for programs, and the DAC model.
- [ ] Real-time clock chip.
- [ ] External I/O: buses and connector.
