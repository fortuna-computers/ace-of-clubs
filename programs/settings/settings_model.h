// The Settings app's model of one page (task 9.4f): the page's keys with the
// value they had when loaded and the value being edited. Plain C, host-tested;
// the config calls come through sm_ops so tests use a fake. A key is "set" or
// not (the UTC offset's "Not set"): a value and a set flag each.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define SM_VALUE_MAX 256   // ACE_CONFIG_VALUE_MAX + 1

typedef struct {
    // 1 when section.key is set (in either file), 0 when not; -1 and errno on error.
    int (*has)(const char *section, const char *key);
    int (*get)(const char *section, const char *key, char *buf, size_t size);
    int (*set)(const char *section, const char *key, const char *value);
    int (*unset)(const char *section, const char *key);
} sm_ops;

typedef struct {
    const char *section, *key;
    char loaded[SM_VALUE_MAX], pending[SM_VALUE_MAX];
    bool loaded_set, pending_set;
    // Filled by sm_apply for a key it wrote: what it replaced.
    bool written;
    char prev[SM_VALUE_MAX];
    bool prev_set;
} sm_key;

typedef struct {
    const sm_ops *ops;
    sm_key *keys;
    int n;
} sm_model;

// The keys' section and key fields are filled by the caller.
void sm_init(sm_model *m, const sm_ops *ops, sm_key *keys, int n);
int sm_find(const sm_model *m, const char *section, const char *key);   // index or -1

// Read every key; pending := loaded. 0, or -1 with errno and *failed = the key.
int sm_load(sm_model *m, int *failed);

// The value being edited, NULL when the key is not set.
const char *sm_get(const sm_model *m, int i);
const char *sm_loaded(const sm_model *m, int i);
// Edit: a value, or NULL for "not set".
void sm_set(sm_model *m, int i, const char *value);

bool sm_key_dirty(const sm_model *m, int i);
bool sm_dirty(const sm_model *m);

// Write the changed keys, in order; each written key becomes the loaded one
// (and keeps the old one in prev). -1 with errno and *failed on the first
// error: the keys before it stay written.
int sm_apply(sm_model *m, int *failed);

// Drop the edits.
void sm_revert(sm_model *m);

// Unset every key in the config (also the unchanged ones), then load again.
// Errors as sm_apply.
int sm_restore(sm_model *m, int *failed);
