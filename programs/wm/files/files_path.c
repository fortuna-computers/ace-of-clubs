// files_path.c: see files_path.h.
#include "files_path.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

int fp_volume(const char *path, char *out, size_t n)
{
    while (*path == '/')
        path++;
    size_t len = strcspn(path, "/");
    if (len >= n) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(out, path, len);
    out[len] = '\0';
    return 0;
}

bool fp_same_volume(const char *a, const char *b)
{
    char va[FP_NAME_MAX + 1], vb[FP_NAME_MAX + 1];
    if (fp_volume(a, va, sizeof va) < 0 || fp_volume(b, vb, sizeof vb) < 0)
        return false;
    return strcmp(va, vb) == 0;
}

bool fp_inside(const char *dir, const char *path)
{
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/')
        n--;
    if (n == 1 && dir[0] == '/')
        return path[0] == '/';
    if (strncmp(dir, path, n) != 0)
        return false;
    return path[n] == '\0' || path[n] == '/';
}

static size_t trimmed_len(const char *dir)
{
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/')
        n--;
    return n;
}

bool fp_under_home(const char *home, const char *path)
{
    return home != NULL && trimmed_len(home) > 1 && fp_inside(home, path);
}

const char *fp_home_rest(const char *home, const char *path)
{
    return path + trimmed_len(home);
}

bool fp_read_only(const char *path)
{
    return strcmp(path, "/") == 0 || fp_inside("/sys", path);
}

bool fp_valid_name(const char *name)
{
    if (name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    if (strchr(name, '/'))
        return false;
    return strlen(name) <= FP_NAME_MAX;
}

int fp_join(char *out, size_t n, const char *dir, const char *name)
{
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    int w = snprintf(out, n, "%s%s%s", dir, sep, name);
    if (w < 0 || (size_t)w >= n) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

int fp_parent(char *out, size_t n, const char *path)
{
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/')
        len--;
    while (len > 1 && path[len - 1] != '/')
        len--;
    while (len > 1 && path[len - 1] == '/')
        len--;
    if (len == 0)
        len = 1;   // no slash at all: treat as the root
    if (len >= n) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(out, path, len);
    out[len] = '\0';
    return 0;
}

int fp_copy_name(char *out, size_t n, const char *dir, const char *name,
                 bool (*exists)(const char *path))
{
    char path[FP_PATH_MAX];
    for (int i = 0; i <= 99; i++) {
        int w;
        if (i == 0)
            w = snprintf(out, n, "%s", name);
        else if (i == 1)
            w = snprintf(out, n, "Copy of %s", name);
        else
            w = snprintf(out, n, "Copy (%d) of %s", i, name);
        if (w < 0 || (size_t)w >= n) {
            errno = ENAMETOOLONG;
            return -1;
        }
        if (fp_join(path, sizeof path, dir, out) < 0)
            return -1;
        if (!exists(path))
            return 0;
    }
    errno = EEXIST;
    return -1;
}

static bool name_in(const char *const *list, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (strcmp(list[i], name) == 0)
            return true;
    return false;
}

void fp_roots_diff(const char *const *old, int n_old, const char *const *cur, int n_cur,
                   bool *drop, bool *add)
{
    for (int i = 0; i < n_old; i++)
        drop[i] = !name_in(cur, n_cur, old[i]);
    for (int j = 0; j < n_cur; j++)
        add[j] = !name_in(old, n_old, cur[j]);
}
