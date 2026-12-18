// ftp_pane.c: see ftp_pane.h.
#include "ftp_pane.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "fmt_util.h"

bool fp_is_folder(const ftp_entry *e) { return e->type == FTP_DIR || e->type == FTP_LINK; }

static int cmp(const void *pa, const void *pb)
{
    const ftp_entry *a = pa, *b = pb;
    bool da = a->type == FTP_DIR, db = b->type == FTP_DIR;
    if (da != db) return da ? -1 : 1;
    int c = strcasecmp(a->name, b->name);
    return c != 0 ? c : strcmp(a->name, b->name);
}

void fp_sort(ftp_entry *e, int n)
{
    if (n > 1) qsort(e, (size_t)n, sizeof *e, cmp);
}

void fp_row_text(const ftp_entry *e, char *out, size_t size)
{
    char sz[24] = "", date[24] = "";
    if (e->type != FTP_DIR && e->size >= 0) fmt_size((off_t)e->size, sz, sizeof sz);
    if (e->mtime != 0) fmt_date(e->mtime, date, sizeof date);
    snprintf(out, size, "%s\t%s\t%s", e->name, sz, date);
}

void fp_parent(const char *path, char *out, size_t size)
{
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    while (n > 1 && path[n - 1] != '/') n--;
    while (n > 1 && path[n - 1] == '/') n--;
    if (n == 0) n = 1;
    snprintf(out, size, "%.*s", (int)n, path[0] == '/' ? path : "/");
}

bool fp_join(const char *dir, const char *name, char *out, size_t size)
{
    int n = snprintf(out, size, "%s%s%s", dir, strcmp(dir, "/") == 0 ? "" : "/", name);
    return n >= 0 && (size_t)n < size;
}

bool fp_has_up(const char *path) { return strcmp(path, "/") != 0; }

int fp_read_local(const char *path, ftp_entry **out, int *n)
{
    DIR *d = opendir(path);
    if (d == NULL) return -1;
    ftp_entry *v = NULL;
    int count = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (count == cap) {
            int ncap = cap == 0 ? 32 : cap * 2;
            ftp_entry *nv = realloc(v, (size_t)ncap * sizeof *v);
            if (nv == NULL) goto nomem;
            v = nv;
            cap = ncap;
        }
        char full[1024];
        struct stat st;
        ftp_entry *e = &v[count];
        e->name = strdup(de->d_name);
        if (e->name == NULL) goto nomem;
        e->type = FTP_FILE;
        e->size = -1;
        e->mtime = 0;
        if (fp_join(path, de->d_name, full, sizeof full) && stat(full, &st) == 0) {
            e->type = S_ISDIR(st.st_mode) ? FTP_DIR : S_ISREG(st.st_mode) ? FTP_FILE : FTP_OTHER;
            e->size = S_ISREG(st.st_mode) ? (int64_t)st.st_size : -1;
            e->mtime = st.st_mtime;
        }
        count++;
    }
    closedir(d);
    *out = v;
    *n = count;
    return 0;
nomem:
    closedir(d);
    ftp_entries_free(v, count);
    errno = ENOMEM;
    return -1;
}

fp_open_rule fp_open_check(int64_t size, int64_t free)
{
    if (size >= 0 && size > free)
        return FP_OPEN_NO_ROOM;
    if (size > FP_OPEN_ASK_BYTES)
        return FP_OPEN_ASK;
    return FP_OPEN_GO;
}
