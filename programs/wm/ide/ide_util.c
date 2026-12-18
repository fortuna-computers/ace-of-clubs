// ide_util.c -- the IDE window's pure helpers. See ide_util.h.
#include "ide_util.h"
#include "ide_kind.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ace/path.h>
#include <path_util.h>

bool ide_tree_shown(const char *name)
{
    return name[0] != '\0' && name[0] != '.';
}

static int entry_cmp(const void *a, const void *b)
{
    const ide_entry *x = a, *y = b;
    if (x->dir != y->dir)
        return x->dir ? -1 : 1;
    int c = strcasecmp(x->name, y->name);
    return c != 0 ? c : strcmp(x->name, y->name);
}

void ide_tree_sort(ide_entry *e, size_t n)
{
    if (n > 1)
        qsort(e, n, sizeof *e, entry_cmp);
}

void ide_tab_name(const char *const *paths, int n, int i, char *out, size_t size)
{
    const char *name = path_base(paths[i]);
    bool twin = false;
    for (int k = 0; k < n && !twin; k++)
        twin = k != i && strcmp(path_base(paths[k]), name) == 0;
    if (!twin) {
        snprintf(out, size, "%s", name);
        return;
    }
    // The parent folder's name: the part between the last two slashes.
    const char *end = name > paths[i] ? name - 1 : paths[i];
    const char *start = end;
    while (start > paths[i] && start[-1] != '/')
        start--;
    snprintf(out, size, "%s - %.*s/", name, (int)(end - start), start);
}

// Length of the valid UTF-8 sequence at s[i] (s has len bytes), 0 when invalid or NUL.
static size_t seq_len(const unsigned char *s, size_t i, size_t len)
{
    unsigned char c = s[i];
    if (c == 0)
        return 0;
    if (c < 0x80)
        return 1;
    size_t n = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xC2 && c <= 0xDF ? 2 : 0;
    if (n == 0 || i + n > len)
        return 0;
    for (size_t k = 1; k < n; k++)
        if ((s[i + k] & 0xC0) != 0x80)
            return 0;
    unsigned char d = s[i + 1];
    if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) || (c == 0xF0 && d < 0x90)
        || (c == 0xF4 && d > 0x8F))
        return 0;   // overlongs, surrogates, > U+10FFFF
    return n;
}

char *ide_text_fix(const char *s, size_t len, size_t *bad)
{
    const unsigned char *u = (const unsigned char *)s;
    *bad = 0;
    char *out = malloc(len * 3 + 1);
    if (out == NULL)
        return NULL;
    size_t o = 0;
    for (size_t i = 0; i < len;) {
        size_t n = seq_len(u, i, len);
        if (n == 0) {
            memcpy(out + o, "\xEF\xBF\xBD", 3);
            o += 3;
            (*bad)++;
            i++;
        } else {
            memcpy(out + o, s + i, n);
            o += n;
            i += n;
        }
    }
    out[o] = '\0';
    // Shrink when the text was clean or nearly (the usual case).
    char *small = realloc(out, o + 1);
    return small != NULL ? small : out;
}

bool ide_name_ok(const char *name)
{
    size_t n = strlen(name);
    if (n < 1 || n > 63 || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    for (size_t i = 0; i < n; i++)
        if (name[i] == '/' || (unsigned char)name[i] < 0x20)
            return false;
    return true;
}

int ide_md_link_path(const char *from, const char *link, char *out, size_t size)
{
    size_t ll = strcspn(link, "#?");
    size_t colon = strcspn(link, ":/");
    if (ll == 0 || link[colon] == ':')
        return -1;
    char joined[512];
    if (link[0] == '/') {
        if (ll >= sizeof joined)
            return -1;
        snprintf(joined, sizeof joined, "%.*s", (int)ll, link);
    } else {
        const char *slash = strrchr(from, '/');
        int dl = slash != NULL ? (int)(slash - from) : 0;
        if ((size_t)snprintf(joined, sizeof joined, "%.*s/%.*s", dl, from, (int)ll, link)
            >= sizeof joined)
            return -1;
    }
    if (!ace_path_resolve("/", joined, out, size))
        return -1;
    size_t len = strlen(out);
    const char *name = strrchr(out, '/');
    if (len == 0 || ide_file_kind(name != NULL ? name + 1 : out, "", 0) != IDE_KIND_MARKDOWN)
        return -1;
    return 0;
}

const char *ide_porcelain_conflict(const char *line)
{
    static const char *const codes[] = { "UU", "AA", "DU", "UD" };
    if (strlen(line) < 4 || line[2] != ' ')
        return NULL;
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++)
        if (line[0] == codes[i][0] && line[1] == codes[i][1])
            return line + 3;
    return NULL;
}

// ---- Teal files ---------------------------------------------------------------------------

#define TL_DEPTH_MAX 16

typedef struct {
    ide_dir_reader read;
    void *user;
    bool decls;
    char **v;
    int n, cap;
} tl_walk;

static bool ends_with(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail);
    return a > b && strcmp(s + a - b, tail) == 0;
}

static int tl_add(tl_walk *w, const char *path)
{
    if (w->n == w->cap) {
        int cap = w->cap > 0 ? w->cap * 2 : 16;
        char **v = realloc(w->v, (size_t)cap * sizeof *v);
        if (v == NULL)
            return -1;
        w->v = v;
        w->cap = cap;
    }
    size_t len = strlen(path) + 1;
    if ((w->v[w->n] = malloc(len)) == NULL)
        return -1;
    memcpy(w->v[w->n], path, len);
    w->n++;
    return 0;
}

static int tl_walk_dir(tl_walk *w, const char *rel, int depth)
{
    ide_entry *e = NULL;
    size_t n = 0;
    if (w->read(rel, &e, &n, w->user) != 0)
        return -1;
    int rc = 0;
    for (size_t i = 0; i < n && rc == 0; i++) {
        char path[IDE_PATH_MAX];
        if (!ide_tree_shown(e[i].name)
            || (size_t)snprintf(path, sizeof path, "%s%s%s", rel, rel[0] != '\0' ? "/" : "", e[i].name) >= sizeof path)
            continue;
        if (e[i].dir) {
            if (depth + 1 < TL_DEPTH_MAX)
                rc = tl_walk_dir(w, path, depth + 1);
        } else if (ends_with(e[i].name, ".tl") && (w->decls || !ends_with(e[i].name, ".d.tl"))) {
            rc = tl_add(w, path);
        }
    }
    int err = errno;
    for (size_t i = 0; i < n; i++)
        free(e[i].name);
    free(e);
    errno = err;
    return rc;
}

static int str_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

int ide_tl_files(ide_dir_reader read, void *user, bool decls, char ***out)
{
    tl_walk w = { .read = read, .user = user, .decls = decls };
    if (tl_walk_dir(&w, "", 0) != 0) {
        int err = errno != 0 ? errno : EIO;
        ide_tl_files_free(w.v, w.n);
        errno = err;
        return -1;
    }
    if (w.n > 1)
        qsort(w.v, (size_t)w.n, sizeof *w.v, str_cmp);
    *out = w.v;
    return w.n;
}

void ide_tl_files_free(char **v, int n)
{
    for (int i = 0; i < n; i++)
        free(v[i]);
    free(v);
}

const char *ide_main_pick(bool has_tl, bool has_lua)
{
    return has_tl ? IDE_MAIN_TL : has_lua ? IDE_MAIN : NULL;
}

int ide_play_dir(const char *root, bool has_ram, char *out, size_t size)
{
    int n = has_ram ? snprintf(out, size, "%s%s", IDE_RAM_BUILD, root) : -1;
    if (n >= 0 && (size_t)n < size)
        return 1;
    snprintf(out, size, "%s", IDE_COMPILED);
    return 0;
}

// path under dir ("dir/" prefix) as a .lua: the Teal source name in out. 0 when not.
static int lua_to_tl(const char *path, const char *dir, size_t dir_len, char *out, size_t size)
{
    size_t len = strlen(path);
    if (strncmp(path, dir, dir_len) != 0 || path[dir_len] != '/' || len <= dir_len + 1 + 4
        || strcmp(path + len - 4, ".lua") != 0)
        return 0;
    const char *rel = path + dir_len + 1;
    size_t n = len - (dir_len + 1) - 4;       // without ".lua"
    if (n + 3 >= size)
        return 0;
    memcpy(out, rel, n);
    strcpy(out + n, ".tl");
    return 1;
}

int ide_compiled_source(const char *path, const char *build_dir, char *out, size_t size)
{
    if (build_dir != NULL && build_dir[0] == '/'
        && lua_to_tl(path, build_dir, strlen(build_dir), out, size))
        return 1;
    while (path[0] == '.' && path[1] == '/')
        path += 2;
    return lua_to_tl(path, IDE_COMPILED, strlen(IDE_COMPILED), out, size);
}
