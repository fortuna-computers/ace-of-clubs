# ace/config.h

The system's settings, as `section.key = value`. They are two layers of one INI file: `/sys/etc/system.conf` (the built-in defaults, read-only) and `/sd/etc/system.conf` (the user's); a key set on the SD card counts instead of the built-in one. The files are read on every call, so edits made by hand apply at once. The settings and their meaning are in [Configuration](../../user/configuration.md); the shell command is [config](../../user/apps/shell/config.md).

Section and key names are 1 to `ACE_CONFIG_NAME_MAX` (31) characters of `A-Za-z0-9_-`. Values are up to `ACE_CONFIG_VALUE_MAX` (255) bytes, with no line break and no space at either end. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does. `EINVAL` means a bad name; `EIO` means a file could not be read (the debug console says why).

## Functions

- [`ace_config_has`](#ace_config_has)
- [`ace_config_get`](#ace_config_get)
- [`ace_config_set`](#ace_config_set)
- [`ace_config_unset`](#ace_config_unset)
- [`ace_config_entry`](#ace_config_entry)

## ace_config_has

### Synopsis

```c fragment
int ace_config_has(const char *section, const char *key);
```

Lua: `ace.config_has(section, key)`

### Description

Tells whether `section.key` is set in either file.

### Parameters

- `section, key`: the names

### Return value

1 if it is set, 0 if not. In Lua, `true` or `false`.

## ace_config_get

### Synopsis

```c fragment
int ace_config_get(const char *section, const char *key, const char *dflt,
                   char *buf, size_t size);
```

Lua: `ace.config_get(section, key [, default])`

### Description

Copies the value of `section.key` into `buf`, or `dflt` when it is not set.

### Parameters

- `dflt`: the value to use when it is not set (`NULL` means "")
- `buf, size`: where to put it

### Return value

0, or -1 with `ERANGE` when `buf` is too small (it then holds ""). In Lua: the value, or the default (or `nil`) when the key is not set.

## ace_config_set

### Synopsis

```c fragment
int ace_config_set(const char *section, const char *key, const char *value);
```

Lua: `ace.config_set(section, key, value)`

### Description

Sets `section.key` in `/sd/etc/system.conf`, keeping the file's other lines and comments.

### Return value

0, or -1 with `EINVAL` (a bad name or value), `ENODEV` (no SD card mounted at `/sd`) or `EFBIG` (the file would grow over 16 KB).

## ace_config_unset

### Synopsis

```c fragment
int ace_config_unset(const char *section, const char *key);
```

Lua: `ace.config_unset(section, key)`

### Description

Removes `section.key` from `/sd/etc/system.conf`, so the built-in value (if any) counts again.

### Return value

0, also when it was not there. Errors as `ace_config_set`.

## ace_config_entry

### Synopsis

```c fragment
typedef struct {
    char section[ACE_CONFIG_NAME_MAX + 1];
    char key[ACE_CONFIG_NAME_MAX + 1];
    char value[ACE_CONFIG_VALUE_MAX + 1];
    int from_sd;         // 1: set in /sd/etc, 0: the built-in value
} ace_config_entry_t;

int ace_config_entry(int i, ace_config_entry_t *entry);
```

Lua: `ace.config_entries()`

### Description

The `i`-th setting (from 0) of the merged view: the built-in keys in file order, then the keys only the SD card has.

### Parameters

- `i`: the index
- `entry`: filled in

### Return value

0, or -1 with `ENOENT` past the end. In Lua, `config_entries()` returns the whole list as a table of `{ section, key, value, from_sd }`.
