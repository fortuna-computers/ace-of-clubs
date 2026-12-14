// ide_recent.c -- the recent-projects list. See ide_recent.h.
#include "ide_recent.h"

#include <stdio.h>
#include <string.h>

void ide_recent_remove(ide_recent *r, const char *path)
{
    for (int i = 0; i < r->n; i++) {
        if (strcmp(r->path[i], path)) continue;
        memmove(r->path[i], r->path[i + 1], (size_t)(r->n - i - 1) * IDE_PATH_MAX);
        r->n--;
        return;
    }
}

void ide_recent_push(ide_recent *r, const char *path)
{
    if (!*path || strlen(path) >= IDE_PATH_MAX) return;
    ide_recent_remove(r, path);
    if (r->n == IDE_RECENT_MAX) r->n--;                     // the oldest falls off
    memmove(r->path[1], r->path[0], (size_t)r->n * IDE_PATH_MAX);
    strcpy(r->path[0], path);
    r->n++;
}

int ide_recent_load(ide_recent *r, const ide_recent_ops *ops)
{
    r->n = 0;
    for (int i = 1; i <= IDE_RECENT_MAX; i++) {
        char key[16], val[IDE_PATH_MAX];
        snprintf(key, sizeof key, "recent%d", i);
        if (ops->get(key, val, sizeof val, ops->user) != 0 || !*val) continue;
        int dup = 0;
        for (int j = 0; j < r->n; j++)
            if (!strcmp(r->path[j], val)) dup = 1;
        if (!dup) strcpy(r->path[r->n++], val);
    }
    return 0;
}

int ide_recent_save(const ide_recent *r, const ide_recent_ops *ops)
{
    int rc = 0;
    for (int i = 1; i <= IDE_RECENT_MAX; i++) {
        char key[16];
        snprintf(key, sizeof key, "recent%d", i);
        if (ops->set(key, i <= r->n ? r->path[i - 1] : NULL, ops->user) != 0) rc = -1;
    }
    return rc;
}
