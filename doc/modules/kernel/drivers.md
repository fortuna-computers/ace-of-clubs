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

## Open questions

- [ ] Graphics: who owns the SPI bus in each video mode, and how a game takes it over.
- [ ] Audio: API for programs, and the DAC model.
- [ ] Real-time clock chip.
- [ ] External I/O: buses and connector.
