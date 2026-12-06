// Ace of Clubs: the system's settings, as section.key = value. Two layers of
// one INI file: /rom/etc/system.conf (built-in defaults, read-only) and
// /sd/etc/system.conf (the user's); a key set on the SD card counts instead
// of the built-in one. The files are read on every call, so edits made by
// hand apply at once.
//
// Section and key names are 1..ACE_CONFIG_NAME_MAX of [A-Za-z0-9_-]. Values
// are up to ACE_CONFIG_VALUE_MAX bytes, with no line break and no space at
// either end. Every call returns -1 and sets errno on failure: EINVAL for a
// bad name, EIO when a file could not be read (the debug console says why).
#pragma once

#include <stddef.h>

#define ACE_CONFIG_NAME_MAX  31
#define ACE_CONFIG_VALUE_MAX 255

typedef struct {
    char section[ACE_CONFIG_NAME_MAX + 1];
    char key[ACE_CONFIG_NAME_MAX + 1];
    char value[ACE_CONFIG_VALUE_MAX + 1];
    int from_sd;         // 1: set in /sd/etc, 0: the built-in value
} ace_config_entry_t;

// 1 if section.key is set (in either file), 0 if not.
int ace_config_has(const char *section, const char *key);

// Copy section.key's value into buf, or dflt (NULL: "") when it isn't set.
// ERANGE: buf is too small (it then holds "").
int ace_config_get(const char *section, const char *key, const char *dflt,
                   char *buf, size_t size);

// Set section.key in /sd/etc/system.conf, keeping the file's other lines and
// comments. EINVAL also for a bad value; ENODEV: no SD card mounted at /sd;
// EFBIG: the file would grow over 16 KB.
int ace_config_set(const char *section, const char *key, const char *value);

// Remove section.key from /sd/etc/system.conf, so the built-in value (if
// any) counts again. 0 when it wasn't there; errors as ace_config_set.
int ace_config_unset(const char *section, const char *key);

// The i-th setting (0..) of the merged view: the built-in keys in file
// order, then the keys only the SD card has. ENOENT past the end.
int ace_config_entry(int i, ace_config_entry_t *entry);
