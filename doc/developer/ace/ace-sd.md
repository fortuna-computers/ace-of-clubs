# ace/sd.h

The SD card as raw 512-byte sectors, below the file system ([ace/fs.h](ace-fs.md)). Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does. `ACE_SD_SECTOR_SIZE` is 512.

## Functions

- [`ace_sd_present`](#ace_sd_present)
- [`ace_sd_info`](#ace_sd_info)
- [`ace_sd_read`](#ace_sd_read)
- [`ace_sd_write`](#ace_sd_write)

## ace_sd_present

### Synopsis

```c fragment
bool ace_sd_present(void);
```

Lua: `ace.sd_present()`

### Description

Tells whether a card is in the slot (the card-detect switch).

### Return value

`true` or `false`.

## ace_sd_info

### Synopsis

```c fragment
typedef struct {
    char type[12];          // "SDSC", "SDHC/SDXC"
    uint32_t sector_count;  // capacity = sector_count * 512
    uint32_t freq_khz;      // bus clock in use
    int manufacturer;       // from the card's CID register
    char oem[3];            // 2 chars + NUL
    char name[6];           // 5 chars + NUL
    int revision;           // BCD (0x10 = 1.0)
    uint32_t serial;
    int year, month;        // manufacture date
} ace_sd_info_t;

int ace_sd_info(ace_sd_info_t *info);
```

Lua: `ace.sd_info()`

### Description

The card's identity and size. Starts the card if it is not started yet.

### Return value

0, or -1 with `ENODEV` or `EIO`. In Lua: `{ type, sectors, size, freq_khz, manufacturer, oem, name, revision, serial, year, month }`.

## ace_sd_read

### Synopsis

```c fragment
int ace_sd_read(uint32_t sector, void *buf, size_t count);
```

### Description

Reads `count` sectors, from `sector` on, into `buf` (`count * 512` bytes). Starts the card if needed. Allowed while the card is mounted.

### Return value

0, or -1 with `ENODEV`, `EINVAL` (past the end of the card) or `EIO`.

### Notes

Not available in Lua, on purpose.

## ace_sd_write

### Synopsis

```c fragment
int ace_sd_write(uint32_t sector, const void *buf, size_t count);
```

### Description

Writes `count` sectors from `buf`, from `sector` on. Only while nothing on the card is mounted (`ace_fs_eject` first): the file system caches what it read, so writing under it would corrupt the card.

### Return value

0, or -1 with `EBUSY` (mounted) and the errors of `ace_sd_read`.

### Notes

Not available in Lua, on purpose.
