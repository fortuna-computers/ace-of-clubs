// The Settings app's themes (task 9.4f): the keys the Appearance page owns,
// the check of a color value, and the theme files (/sys/etc/themes/*.conf,
// /sd/etc/themes/*.conf: INI with [wm] and [ui] like system.conf). Plain C,
// host-tested; the page reads the files and the folders.
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum { ST_COLOR, ST_COLOR_NONE, ST_FONT } st_kind;   // 0-15; 0-15 or "none"; 0-4

typedef struct {
    const char *section, *key, *label;
    st_kind kind;
} st_key;

#define ST_NKEYS 21
extern const st_key st_keys[ST_NKEYS];   // the Appearance page's keys, in the page's order

// Is value a good one for the key's kind?
bool st_valid(st_kind kind, const char *value);

// What a theme file names. Keys it leaves out keep the current value.
typedef struct {
    bool has[ST_NKEYS];
    char val[ST_NKEYS][8];
    int ignored;   // keys of other pages or unknown ones
    int bad;       // keys with a bad value (left out)
} st_theme;

// Parse a theme file's text. Never fails: bad keys are counted and skipped.
void st_parse(const char *text, st_theme *t);

// Does the theme name at least one key, and every key it names equal vals[i]?
// vals[i] is the page's value of key i (NULL: not set).
bool st_matches(const st_theme *t, const char *const vals[ST_NKEYS]);

// "high-contrast.conf" -> "High-contrast". false (out untouched) for a file
// that isn't "<name>.conf" or whose name doesn't fit.
bool st_name(const char *file, char *out, size_t size);

#define ST_THEMES_MAX 16
#define ST_NAME_MAX 32
#define ST_PATH_MAX 96

typedef struct {
    char name[ST_NAME_MAX];
    char path[ST_PATH_MAX];
} st_entry;

typedef struct {
    st_entry e[ST_THEMES_MAX];
    int n;
} st_list;

// Add dir/file when it is a theme file; a theme of the same name already
// there is replaced (a user's file over a built-in one). false: not added.
bool st_list_add(st_list *l, const char *dir, const char *file);
void st_list_sort(st_list *l);   // by name
