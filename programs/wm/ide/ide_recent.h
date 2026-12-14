// ide_recent.h -- the IDE's last 8 projects, newest first.
#ifndef IDE_RECENT_H
#define IDE_RECENT_H
#include <stddef.h>
#include "ide_project.h"          // IDE_PATH_MAX

#define IDE_RECENT_MAX 8
typedef struct { char path[IDE_RECENT_MAX][IDE_PATH_MAX]; int n; } ide_recent;

void ide_recent_push(ide_recent *r, const char *path);     // to the front, no duplicates
void ide_recent_remove(ide_recent *r, const char *path);

// Load and save through callbacks (the program passes ace_config_get/_set/_unset on
// section "ide", keys recent1..recent8), so the tests need no config file.
typedef struct {
    int (*get)(const char *key, char *buf, size_t n, void *user);  // 0 found, -1 not
    int (*set)(const char *key, const char *value, void *user);    // value NULL: unset
    void *user;
} ide_recent_ops;
int ide_recent_load(ide_recent *r, const ide_recent_ops *ops);   // gaps skipped; 0
int ide_recent_save(const ide_recent *r, const ide_recent_ops *ops);  // 0, or -1 if a set failed

#endif
