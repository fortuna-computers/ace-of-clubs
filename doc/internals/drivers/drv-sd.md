# sd.h (driver)

SD card driver: the card as a block device, an array of 512-byte sectors.

The card sits on SPI3 (pins in .claude/modules/kernel/drivers.md). The board
boots without a card: sd_init() only sets up the bus, and sd_start()
talks to the card when someone needs it (kshell's `sd`, the fs module).

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`sd_init`](#sd_init)
- [`sd_present`](#sd_present)
- [`sd_start`](#sd_start)
- [`sd_info`](#sd_info)
- [`sd_read`](#sd_read)
- [`sd_write`](#sd_write)

## Types and constants

```c fragment
#define SD_SECTOR_SIZE 512
```

```c fragment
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
```

## sd_init

### Synopsis

```c fragment
esp_err_t sd_init(void);
```

### Description

Set up SPI3 and the card-detect pin. Call once at boot. Does not touch
the card.

## sd_present

### Synopsis

```c fragment
bool sd_present(void);
```

### Description

Is a card in the slot? (reads card detect, GPIO 17)

## sd_start

### Synopsis

```c fragment
esp_err_t sd_start(void);
```

### Description

Power up and identify the card. Call again after a card swap.
ESP_ERR_NOT_FOUND if the slot is empty.

## sd_info

### Synopsis

```c fragment
esp_err_t sd_info(sd_info_t *info);
```

### Description

Info about the started card. ESP_ERR_INVALID_STATE if not started.

## sd_read

### Synopsis

```c fragment
esp_err_t sd_read(uint32_t sector, void *buf, size_t count);
```

### Description

Read count sectors, starting at sector, into buf (count * SD_SECTOR_SIZE
bytes). ESP_ERR_INVALID_STATE if not started, ESP_ERR_INVALID_SIZE if the
sectors run past the end of the card.

## sd_write

### Synopsis

```c fragment
esp_err_t sd_write(uint32_t sector, const void *buf, size_t count);
```

### Description

Write count sectors from buf, starting at sector. Same errors as sd_read.
