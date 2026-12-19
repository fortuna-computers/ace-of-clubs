// bookmarks (17.2e1): see bookmarks.h.
#include "bookmarks.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// strndup is not in the kernel's symbol list (symbols.txt).
static char *dup_n(const char *s, size_t n)
{
    char *p = malloc(n + 1);
    if (p == NULL)
        return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

#define FILE_MAX (64 * 1024)

// One line of the file, in file order. A good line has url != NULL; any other kept line has
// only raw (the text without its newline).
typedef struct {
    char *url;
    char *title;
    char *desc;    // "" when none (good lines only)
    char *raw;
} entry;

struct bm_list {
    entry *e;
    int n, cap;
    int good;
};

static void entry_clear(entry *x)
{
    free(x->url);
    free(x->title);
    free(x->desc);
    free(x->raw);
    memset(x, 0, sizeof *x);
}

static void clear(bm_list *l)
{
    for (int i = 0; i < l->n; i++)
        entry_clear(&l->e[i]);
    l->n = l->good = 0;
}

bm_list *bm_new(void)
{
    bm_list *l = calloc(1, sizeof *l);
    if (l == NULL)
        errno = ENOMEM;
    return l;
}

void bm_free(bm_list *l)
{
    if (l == NULL)
        return;
    clear(l);
    free(l->e);
    free(l);
}

// A new slot at the end, zeroed; NULL and ENOMEM when out of memory.
static entry *slot_new(bm_list *l)
{
    if (l->n == l->cap) {
        int cap = l->cap != 0 ? 2 * l->cap : 16;
        entry *e = realloc(l->e, (size_t)cap * sizeof *e);
        if (e == NULL) {
            errno = ENOMEM;
            return NULL;
        }
        l->e = e;
        l->cap = cap;
    }
    entry *x = &l->e[l->n++];
    memset(x, 0, sizeof *x);
    return x;
}

// Text for storage (a title or a description): tabs and newlines as spaces, cut at max bytes
// on a boundary. len is the text's length. Returns malloc'd text, NULL and ENOMEM.
static char *clean_text(const char *t, size_t len, size_t max)
{
    if (len > max) {
        len = max;
        while (len > 0 && ((unsigned char)t[len] & 0xC0) == 0x80)
            len--;   // t[len] is a continuation byte: back up to the sequence's start
    }
    char *s = malloc(len + 1);
    if (s == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    for (size_t i = 0; i < len; i++)
        s[i] = (t[i] == '\t' || t[i] == '\n' || t[i] == '\r') ? ' ' : t[i];
    s[len] = '\0';
    return s;
}

static char *clean_title(const char *t, size_t len)
{
    return clean_text(t, len, BM_TITLE_MAX);
}

static bool url_ok(const char *url)
{
    return url != NULL && *url != '\0' && strpbrk(url, "\t\n") == NULL;
}

// Appends one line of text (no newline) to the list.
static int add_line(bm_list *l, const char *line, size_t len)
{
    if (len > 0 && line[len - 1] == '\r')
        len--;
    if (len == 0)
        return 0;   // blank: dropped
    const char *tab = memchr(line, '\t', len);
    entry *x = slot_new(l);
    if (x == NULL)
        return -1;
    if (tab != NULL && tab > line && l->good < BM_MAX) {
        x->url = dup_n(line, (size_t)(tab - line));
        const char *t = tab + 1, *end = line + len;
        const char *tab2 = memchr(t, '\t', (size_t)(end - t));
        x->title = clean_title(t, (size_t)((tab2 != NULL ? tab2 : end) - t));
        x->desc = tab2 != NULL ? clean_text(tab2 + 1, (size_t)(end - tab2 - 1), BM_DESC_MAX)
                               : calloc(1, 1);
        if (x->url == NULL || x->title == NULL || x->desc == NULL) {
            entry_clear(x);
            l->n--;
            errno = ENOMEM;
            return -1;
        }
        l->good++;
        return 0;
    }
    x->raw = dup_n(line, len);
    if (x->raw == NULL) {
        l->n--;
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

int bm_parse(bm_list *l, const char *text, size_t len)
{
    if (l == NULL || (text == NULL && len > 0)) {
        errno = EINVAL;
        return -1;
    }
    clear(l);
    size_t pos = 0;
    while (pos < len) {
        const char *nl = memchr(text + pos, '\n', len - pos);
        size_t end = nl != NULL ? (size_t)(nl - text) : len;
        if (add_line(l, text + pos, end - pos) != 0) {
            int err = errno;
            clear(l);
            errno = err;
            return -1;
        }
        pos = end + 1;
    }
    return 0;
}

char *bm_format(const bm_list *l, size_t *len)
{
    size_t total = 1;
    for (int i = 0; i < l->n; i++) {
        const entry *x = &l->e[i];
        total += x->url != NULL ? strlen(x->url) + strlen(x->title) + strlen(x->desc) + 3
                                : strlen(x->raw) + 1;
    }
    char *out = malloc(total);
    if (out == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    char *p = out;
    for (int i = 0; i < l->n; i++) {
        const entry *x = &l->e[i];
        if (x->url != NULL && x->desc[0] != '\0')
            p += sprintf(p, "%s\t%s\t%s\n", x->url, x->title, x->desc);
        else if (x->url != NULL)
            p += sprintf(p, "%s\t%s\n", x->url, x->title);
        else
            p += sprintf(p, "%s\n", x->raw);
    }
    *p = '\0';
    if (len != NULL)
        *len = (size_t)(p - out);
    return out;
}

// bm_load's work; *missing (may be NULL) says the file does not exist.
static int load(bm_list *l, const char *path, bool *missing)
{
    clear(l);
    if (missing != NULL)
        *missing = false;
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno == ENOENT) {
            if (missing != NULL)
                *missing = true;
            return 0;
        }
        return -1;
    }
    char *buf = malloc(FILE_MAX + 1);
    if (buf == NULL) {
        fclose(f);
        errno = ENOMEM;
        return -1;
    }
    size_t n = fread(buf, 1, FILE_MAX + 1, f);
    bool bad = ferror(f);
    int err = errno;
    fclose(f);
    int rc = 0;
    if (bad) {
        errno = err != 0 ? err : EIO;
        rc = -1;
    } else if (n > FILE_MAX) {
        errno = EFBIG;
        rc = -1;
    } else {
        rc = bm_parse(l, buf, n);
    }
    err = errno;
    free(buf);
    errno = err;
    return rc;
}

int bm_load(bm_list *l, const char *path)
{
    return load(l, path, NULL);
}

int bm_load_or_default(bm_list *l, const char *home_path, const char *rom_path, bool *from_rom)
{
    bool missing = false;
    if (from_rom != NULL)
        *from_rom = false;
    int rc = load(l, home_path, &missing);
    if (!missing)
        return rc;
    rc = load(l, rom_path, &missing);
    if (rc == 0 && !missing && from_rom != NULL)
        *from_rom = true;
    return rc;
}

int bm_save(const bm_list *l, const char *path)
{
    size_t len = 0;
    char *text = bm_format(l, &len);
    if (text == NULL)
        return -1;
    char tmp[512];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        free(text);
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (f == NULL) {
        int err = errno;
        free(text);
        errno = err;
        return -1;
    }
    bool ok = fwrite(text, 1, len, f) == len;
    ok = fflush(f) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    free(text);
    if (ok && rename(tmp, path) == 0)
        return 0;
    int err = errno != 0 ? errno : EIO;
    remove(tmp);
    errno = err;
    return -1;
}

// The slot of the i-th good line, or -1 and EINVAL.
static int slot_of(const bm_list *l, int i)
{
    if (i < 0 || i >= l->good) {
        errno = EINVAL;
        return -1;
    }
    int g = 0;
    for (int s = 0; s < l->n; s++) {
        if (l->e[s].url != NULL && g++ == i)
            return s;
    }
    errno = EINVAL;
    return -1;
}

int bm_count(const bm_list *l)
{
    return l->good;
}

const char *bm_url(const bm_list *l, int i)
{
    int s = slot_of(l, i);
    return s < 0 ? NULL : l->e[s].url;
}

const char *bm_title(const bm_list *l, int i)
{
    int s = slot_of(l, i);
    return s < 0 ? NULL : l->e[s].title;
}

int bm_add(bm_list *l, const char *url, const char *title)
{
    if (!url_ok(url)) {
        errno = EINVAL;
        return -1;
    }
    if (l->good >= BM_MAX) {
        errno = ENOSPC;
        return -1;
    }
    char *t = clean_title(title != NULL ? title : "", title != NULL ? strlen(title) : 0);
    char *u = strdup(url);
    char *d = calloc(1, 1);
    entry *x = (t != NULL && u != NULL && d != NULL) ? slot_new(l) : NULL;
    if (x == NULL) {
        free(t);
        free(u);
        free(d);
        errno = ENOMEM;
        return -1;
    }
    x->url = u;
    x->title = t;
    x->desc = d;
    l->good++;
    return 0;
}

int bm_rename(bm_list *l, int i, const char *title)
{
    int s = slot_of(l, i);
    if (s < 0)
        return -1;
    char *t = clean_title(title != NULL ? title : "", title != NULL ? strlen(title) : 0);
    if (t == NULL)
        return -1;
    free(l->e[s].title);
    l->e[s].title = t;
    return 0;
}

const char *bm_desc(const bm_list *l, int i)
{
    int s = slot_of(l, i);
    return s < 0 ? NULL : l->e[s].desc;
}

int bm_set_desc(bm_list *l, int i, const char *desc)
{
    int s = slot_of(l, i);
    if (s < 0)
        return -1;
    char *d = clean_text(desc != NULL ? desc : "", desc != NULL ? strlen(desc) : 0, BM_DESC_MAX);
    if (d == NULL)
        return -1;
    free(l->e[s].desc);
    l->e[s].desc = d;
    return 0;
}

int bm_move(bm_list *l, int i, int delta)
{
    if (delta != -1 && delta != 1) {
        errno = EINVAL;
        return -1;
    }
    int a = slot_of(l, i);
    if (a < 0)
        return -1;
    if (i + delta < 0 || i + delta >= l->good)
        return 0;
    int b = slot_of(l, i + delta);
    entry *x = &l->e[a], *y = &l->e[b];
    entry tmp = { x->url, x->title, x->desc, NULL };   // swap the contents; raw lines stay put
    x->url = y->url;
    x->title = y->title;
    x->desc = y->desc;
    y->url = tmp.url;
    y->title = tmp.title;
    y->desc = tmp.desc;
    return 0;
}

int bm_delete(bm_list *l, int i)
{
    int s = slot_of(l, i);
    if (s < 0)
        return -1;
    entry_clear(&l->e[s]);
    memmove(&l->e[s], &l->e[s + 1], (size_t)(l->n - s - 1) * sizeof(entry));
    l->n--;
    l->good--;
    return 0;
}

char *bm_url_display(const char *url, char *out, size_t size)
{
    if (size == 0)
        return out;
    const char *auth = strstr(url, "://");
    const char *drop = NULL, *drop_end = NULL;
    if (auth != NULL) {
        auth += 3;
        size_t alen = strcspn(auth, "/?#");
        const char *at = NULL;
        for (const char *p = auth; p < auth + alen; p++)
            if (*p == '@')
                at = p;
        const char *colon = at != NULL ? memchr(auth, ':', (size_t)(at - auth)) : NULL;
        if (colon != NULL)
            drop = colon, drop_end = at;
    }
    size_t o = 0, max = size - 1;
    const char *p = url;
    for (; *p != '\0' && o < max; p++) {
        if (p == drop) {
            p = drop_end - 1;
            continue;
        }
        out[o++] = *p;
    }
    // A cut inside a multi-byte sequence backs up to its start.
    if (*p != '\0' && ((unsigned char)*p & 0xC0) == 0x80) {
        while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80)
            o--;
        if (o > 0)
            o--;
    }
    out[o] = '\0';
    return out;
}
