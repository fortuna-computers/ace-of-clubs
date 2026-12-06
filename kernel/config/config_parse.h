// The config file format, on text in memory: parsing, the merged list of
// settings and editing. Plain C, no I/O (host tests in test/).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define CONFIG_PARSE_NAME_MAX  31    // config.h's CONFIG_NAME_MAX
#define CONFIG_PARSE_VALUE_MAX 255   // config.h's CONFIG_VALUE_MAX

// A line longer than this (its line break not counted) is a bad line.
#define CONFIG_LINE_MAX 320

bool config_name_ok(const char *name);
// Short enough, no line break, no space at either end (it would be trimmed).
bool config_value_ok(const char *value);

// Called for each setting, in file order.
typedef void config_entry_fn(void *ctx, const char *section, const char *key,
                             const char *value);
// Called for each bad line (counted from 1), with why it is bad.
typedef void config_bad_fn(void *ctx, int line, const char *why);

void config_parse(const char *text, size_t len, config_entry_fn *entry,
                  config_bad_fn *bad, void *ctx);

// One setting of the merged view (config_entry in config.h).
typedef struct {
    char section[CONFIG_PARSE_NAME_MAX + 1];
    char key[CONFIG_PARSE_NAME_MAX + 1];
    char value[CONFIG_PARSE_VALUE_MAX + 1];
    bool from_sd;
} config_item_t;

typedef struct {
    config_item_t *items;
    size_t count;
    size_t cap;
} config_list_t;

// Add a setting, or replace the value of the one with the same section and
// key (it keeps its place). False when out of memory.
bool config_list_put(config_list_t *list, const char *section, const char *key,
                     const char *value, bool from_sd);
const config_item_t *config_list_find(const config_list_t *list,
                                      const char *section, const char *key);
void config_list_free(config_list_t *list);

// How big out must be for config_edit of a text of len bytes.
size_t config_edit_size(size_t len, const char *section, const char *key,
                        const char *value);

// Write into out the text with section.key set to value, or removed when
// value is NULL. Every other line is kept as it was. A set replaces the
// key's first line (later ones are dropped, so the new value counts), else
// goes after the last setting of the section's last header, else into a new
// section at the end. Returns the new length; out must hold
// config_edit_size() bytes.
size_t config_edit(const char *text, size_t len, const char *section,
                   const char *key, const char *value, char *out);
