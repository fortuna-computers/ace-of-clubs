// Folder listing, filters and path rules of the file dialog (ui_filedlg.c,
// task 9.2.21). No widgets here: plain functions the host tests call directly.
#include "ui_internal.h"

#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// ---- Filter -----------------------------------------------------------------

// "label|pat;pat|label|pat": a copy of the string with each '|' turned into a
// NUL, so the labels and pattern lists point into it.
int ui__fd_filter_parse(const char *filter, ui_fd_filter *f)
{
    memset(f, 0, sizeof *f);
    if (filter == NULL)
        return 0;
    f->buf = strdup(filter);
    if (f->buf == NULL)
        return -1;
    char *p = f->buf;
    for (;;) {
        char *label = p;
        char *bar = strchr(p, '|');
        if (bar == NULL || f->n == UI_FD_MAX_TYPES)
            goto fail;   // a label with no patterns, or too many pairs
        *bar = '\0';
        char *pats = bar + 1;
        char *next = strchr(pats, '|');
        if (next != NULL)
            *next = '\0';
        if (*label == '\0' || *pats == '\0' || *pats == ';' || pats[strlen(pats) - 1] == ';')
            goto fail;
        f->label[f->n] = label;
        f->pats[f->n] = pats;
        f->n++;
        if (next == NULL)
            break;
        p = next + 1;
    }
    return 0;
fail:
    ui__fd_filter_free(f);
    errno = EINVAL;
    return -1;
}

void ui__fd_filter_free(ui_fd_filter *f)
{
    free(f->buf);
    memset(f, 0, sizeof *f);
}

bool ui__fd_match(const char *pats, const char *name)
{
    if (pats == NULL)
        return true;
    while (*pats != '\0') {
        const char *end = strchr(pats, ';');
        size_t n = end != NULL ? (size_t)(end - pats) : strlen(pats);
        char one[64];
        if (n > 0 && n < sizeof one) {
            memcpy(one, pats, n);
            one[n] = '\0';
            if (fnmatch(one, name, 0) == 0)
                return true;
        }
        if (end == NULL)
            break;
        pats = end + 1;
    }
    return false;
}

// ---- Listing ----------------------------------------------------------------

static int cmp_entry(const void *a, const void *b)
{
    const ui_fd_entry *x = a, *y = b;
    if (x->dir != y->dir)
        return x->dir ? -1 : 1;
    int c = strcasecmp(x->name, y->name);
    return c != 0 ? c : strcmp(x->name, y->name);
}

void ui__fd_free(ui_fd_entry *e, int n)
{
    for (int i = 0; i < n; i++)
        free(e[i].name);
    free(e);
}

int ui__fd_read(const char *dir, const char *pats, bool folders_only, ui_fd_entry **out)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return -1;
    bool root = strcmp(dir, "/") == 0;
    ui_fd_entry *v = NULL;
    int n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || (root && strcmp(name, "mq") == 0))
            continue;
        char full[512];
        if (snprintf(full, sizeof full, "%s%s%s", dir, root ? "" : "/", name) >= (int)sizeof full)
            continue;
        struct stat st;
        if (stat(full, &st) != 0)
            continue;   // vanished, or a broken entry: nothing to pick
        bool isdir = S_ISDIR(st.st_mode);
        if (!isdir && (folders_only || !ui__fd_match(pats, name)))
            continue;
        if (n == cap) {
            int ncap = cap == 0 ? 32 : cap * 2;
            ui_fd_entry *nv = realloc(v, ncap * sizeof *v);
            if (nv == NULL)
                goto nomem;
            v = nv;
            cap = ncap;
        }
        v[n].name = strdup(name);
        if (v[n].name == NULL)
            goto nomem;
        v[n].dir = isdir;
        n++;
    }
    closedir(d);
    qsort(v, n, sizeof *v, cmp_entry);
    *out = v;
    return n;
nomem:
    closedir(d);
    ui__fd_free(v, n);
    errno = ENOMEM;
    return -1;
}

// ---- Paths ------------------------------------------------------------------

int ui__fd_join(const char *dir, const char *typed, char *out, size_t n)
{
    char tmp[2 * UI_FD_PATH_MAX + 2];
    if (typed[0] == '/')
        snprintf(tmp, sizeof tmp, "%s", typed);
    else
        snprintf(tmp, sizeof tmp, "%s/%s", dir, typed);
    if (strlen(tmp) >= sizeof tmp - 1)
        goto toolong;

    char res[UI_FD_PATH_MAX + 1];
    size_t len = 0;   // res holds "/a/b" (len 0: the root)
    for (const char *p = tmp; *p != '\0';) {
        while (*p == '/')
            p++;
        const char *seg = p;
        while (*p != '\0' && *p != '/')
            p++;
        size_t sl = (size_t)(p - seg);
        if (sl == 0 || (sl == 1 && seg[0] == '.'))
            continue;
        if (sl == 2 && seg[0] == '.' && seg[1] == '.') {
            while (len > 0 && res[len - 1] != '/')
                len--;
            if (len > 0)
                len--;   // the '/' before the last component
            continue;
        }
        if (len + 1 + sl > UI_FD_PATH_MAX)
            goto toolong;
        res[len++] = '/';
        memcpy(res + len, seg, sl);
        len += sl;
    }
    if (len == 0)
        res[len++] = '/';
    res[len] = '\0';
    if (len >= n)
        goto toolong;
    memcpy(out, res, len + 1);
    return 0;
toolong:
    errno = ENAMETOOLONG;
    return -1;
}

void ui__fd_parent(const char *path, char *out)
{
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] != '/')
        len--;
    if (len > 1)
        len--;
    memcpy(out, path, len);
    out[len] = '\0';
}

bool ui__fd_readonly(const char *path)
{
    if (strcmp(path, "/") == 0)
        return true;
    return strncmp(path, "/sys", 4) == 0 && (path[4] == '\0' || path[4] == '/');
}
