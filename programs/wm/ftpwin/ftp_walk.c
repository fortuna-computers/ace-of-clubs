// ftp_walk.c: see ftp_walk.h.
#include "ftp_walk.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct fw {
    fw_dir *v;
    int n, cap;
    int skipped, too_deep;
};

fw *fw_new(void) { return calloc(1, sizeof(fw)); }

void fw_dir_free(fw_dir *d)
{
    free(d->remote);
    free(d->local);
    d->remote = d->local = NULL;
}

void fw_free(fw *w)
{
    if (w == NULL) return;
    for (int i = 0; i < w->n; i++) fw_dir_free(&w->v[i]);
    free(w->v);
    free(w);
}

int fw_push(fw *w, const char *remote, const char *local, int depth)
{
    if (depth > FW_MAX_DEPTH) {
        w->too_deep++;
        errno = ELOOP;
        return -1;
    }
    if (w->n == w->cap) {
        int cap = w->cap == 0 ? 8 : w->cap * 2;
        fw_dir *v = realloc(w->v, (size_t)cap * sizeof *v);
        if (v == NULL) { errno = ENOMEM; return -1; }
        w->v = v;
        w->cap = cap;
    }
    fw_dir *d = &w->v[w->n];
    d->remote = strdup(remote);
    d->local = strdup(local);
    d->depth = depth;
    if (d->remote == NULL || d->local == NULL) {
        fw_dir_free(d);
        errno = ENOMEM;
        return -1;
    }
    w->n++;
    return 0;
}

int fw_pop(fw *w, fw_dir *out)
{
    if (w->n == 0) return 0;
    *out = w->v[--w->n];
    return 1;
}

static int child(const char *dir, const char *name, char *out, size_t size)
{
    if (dir[0] == '\0') { out[0] = '\0'; return 0; }   // that side is not used
    int n = snprintf(out, size, "%s%s%s", dir, strcmp(dir, "/") == 0 ? "" : "/", name);
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

int fw_fold(fw *w, const fw_dir *d, const ftp_entry *e, int n, const fw_ops *ops, void *ctx)
{
    for (int i = 0; i < n; i++) {
        char remote[1024], local[1024];
        if (child(d->remote, e[i].name, remote, sizeof remote) != 0
            || child(d->local, e[i].name, local, sizeof local) != 0) {
            w->skipped++;
            continue;
        }
        if (e[i].type == FTP_FILE) {
            if (ops->file(ctx, remote, local, e[i].size) != 0) return -1;
        } else if (e[i].type == FTP_DIR) {
            if (d->depth + 1 > FW_MAX_DEPTH) {
                w->too_deep++;
                continue;
            }
            if (ops->folder(ctx, remote, local) != 0) return -1;
            if (fw_push(w, remote, local, d->depth + 1) != 0) return -1;
        } else {
            w->skipped++;
        }
    }
    return 0;
}

int fw_skipped(const fw *w) { return w->skipped; }
int fw_too_deep(const fw *w) { return w->too_deep; }
int fw_pending(const fw *w) { return w->n; }
