# config.h

Config: the system's settings (Wi-Fi, time zone, boot...), one INI file in
two layers:
  /sys/etc/system.conf   defaults, built into the firmware (read-only)
  /sd/etc/system.conf    the user's own, written by config_set/unset
A setting is section.key; its value is the SD layer's when that has it,
else the ROM layer's. Every call reads the files again (they are small),
so an edit made by hand (vi) applies at once.

Format: "[section]" lines open a section, "key = value" lines inside one
set a key. Names are 1..CONFIG_NAME_MAX of [A-Za-z0-9_-]; values are up to
CONFIG_VALUE_MAX bytes, spaces around them trimmed, no quoting. Lines
starting with # or ; are comments (so a value may hold them). Bad lines
are skipped and logged on the debug console with file:line; for a key
given twice, the last one counts. A missing file is an empty layer.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`config_has`](#config_has)
- [`config_get`](#config_get)
- [`config_set`](#config_set)
- [`config_unset`](#config_unset)
- [`config_entry`](#config_entry)
- [`config_test_mode`](#config_test_mode)
- [`config_test_mode_set`](#config_test_mode_set)

## Types and constants

```c fragment
#define CONFIG_NAME_MAX  31
#define CONFIG_VALUE_MAX 255
```

```c fragment
#define CONFIG_ROM_PATH "/sys/etc/system.conf"
#define CONFIG_SD_DIR   "/sd/etc"
#define CONFIG_SD_PATH  CONFIG_SD_DIR "/system.conf"
```

```c fragment
typedef struct {
    char section[CONFIG_NAME_MAX + 1];
    char key[CONFIG_NAME_MAX + 1];
    char value[CONFIG_VALUE_MAX + 1];
    bool from_sd;        // the value is the SD layer's
} config_entry_t;
```

Errors common to every call: ESP_ERR_INVALID_ARG for a bad section or key
name; ESP_ERR_NO_MEM; ESP_FAIL when a file could not be read or is over
16 KB (logged).

## config_has

### Synopsis

```c fragment
esp_err_t config_has(const char *section, const char *key, bool *found);
```

### Description

Whether section.key is set in either layer.

## config_get

### Synopsis

```c fragment
esp_err_t config_get(const char *section, const char *key, const char *dflt,
                     char *buf, size_t size);
```

### Description

Copy section.key's value into buf, or dflt (NULL: "") when it isn't set.
ESP_ERR_INVALID_SIZE: buf too small (buf then holds "").

## config_set

### Synopsis

```c fragment
esp_err_t config_set(const char *section, const char *key, const char *value);
```

### Description

Set section.key in the SD layer, keeping the file's other lines, comments
included; creates /sd/etc and the file when needed. ESP_ERR_INVALID_ARG
also for a value that is too long, holds a line break or starts or ends
with a space; ESP_ERR_NOT_FOUND: /sd is not mounted; ESP_ERR_INVALID_SIZE:
the file would grow over 16 KB; ESP_FAIL: it could not be written (logged).
Writing nothing new (the same value) leaves the file untouched.

## config_unset

### Synopsis

```c fragment
esp_err_t config_unset(const char *section, const char *key);
```

### Description

Remove section.key from the SD layer, so the ROM default (if any) counts
again. ESP_OK when it wasn't there; errors as config_set.

## config_entry

### Synopsis

```c fragment
esp_err_t config_entry(size_t i, config_entry_t *entry);
```

### Description

The i-th setting (0..) of the merged view: the ROM layer's keys in file
order (with the SD value where SD has one), then the keys only SD has.
ESP_ERR_NOT_FOUND past the end.

## config_test_mode

### Synopsis

```c fragment
bool config_test_mode(void);
```

### Description

Whether test mode is on (it was on at boot). In test mode, for the board test
battery (`test/board/run.py`), the SD layer is a RAM text that starts as
`[init]` / `session = sh` (no window manager, no services), and
`config_set`/`config_unset` edit it, so `/sd/etc/system.conf` is neither read
nor written, and works with no card. The debug console logs `TEST MODE` at the
first config call after boot.

## config_test_mode_set

### Synopsis

```c fragment
esp_err_t config_test_mode_set(bool on);
```

### Description

Set or clear the test mode flag, a key in NVS (the namespace `config`). It
applies from the next boot; the RAM layer is lost at every reset. Kernel-only:
kshell's `testmode on|off` calls it. NVS and not RTC memory, because the
runner resets the board by pulsing EN, which clears RTC memory.
