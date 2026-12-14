// ide_util.c -- the IDE window's pure helpers. See ide_util.h.
#include "ide_util.h"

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
