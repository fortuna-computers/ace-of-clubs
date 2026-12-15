// ide_util.c -- the IDE window's pure helpers. See ide_util.h.
#include "ide_util.h"
#include "ide_kind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s != NULL ? s + 1 : p;
}

void ide_tab_name(const char *const *paths, int n, int i, char *out, size_t size)
{
    const char *name = base_name(paths[i]);
    bool twin = false;
    for (int k = 0; k < n && !twin; k++)
        twin = k != i && strcmp(base_name(paths[k]), name) == 0;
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

int ide_rel_path(const char *root, const char *path, char *out, size_t size)
{
    size_t rl = strlen(root);
    if (strncmp(path, root, rl) != 0 || (path[rl] != '\0' && path[rl] != '/'))
        return -1;
    const char *rel = path + rl + (path[rl] == '/');
    if (strlen(rel) >= size)
        return -1;
    strcpy(out, rel);
    return 0;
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
    // Fold "." and ".." component by component into out.
    size_t len = 0;
    if (size < 2)
        return -1;
    out[0] = '\0';
    for (char *c = joined; *c != '\0';) {
        char *e = c + strcspn(c, "/");
        size_t cl = (size_t)(e - c);
        if (cl == 0 || (cl == 1 && c[0] == '.')) {
            /* skip */
        } else if (cl == 2 && c[0] == '.' && c[1] == '.') {
            char *s = strrchr(out, '/');
            len = s != NULL ? (size_t)(s - out) : 0;
            out[len] = '\0';
        } else {
            if (len + 1 + cl >= size)
                return -1;
            out[len++] = '/';
            memcpy(out + len, c, cl);
            len += cl;
            out[len] = '\0';
        }
        c = *e == '/' ? e + 1 : e;
    }
    const char *name = strrchr(out, '/');
    if (len == 0 || ide_file_kind(name != NULL ? name + 1 : out, "", 0) != IDE_KIND_MARKDOWN)
        return -1;
    return 0;
}

size_t ide_split_args(char *s, char **out, size_t max)
{
    size_t n = 0;
    while (*s != '\0') {
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == '\0')
            break;
        if (n < max)
            out[n] = s;
        n++;
        while (*s != '\0' && *s != ' ' && *s != '\t')
            s++;
        if (*s != '\0')
            *s++ = '\0';
    }
    return n;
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
