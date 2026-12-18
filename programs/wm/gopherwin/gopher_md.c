// gopherwin: Gopher pages as Markdown (see gopher_md.h).
#include "gopher_md.h"

#include "gopher_icons.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define NBSP "\xC2\xA0"

// --- a growing output buffer

typedef struct {
    char *p;
    size_t len, cap;
    int failed;
} out_t;

static void out_put(out_t *o, const char *s, size_t n)
{
    if (o->failed)
        return;
    if (o->len + n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap : 1024;
        while (cap < o->len + n + 1)
            cap *= 2;
        char *p = realloc(o->p, cap);
        if (p == NULL) {
            o->failed = 1;
            return;
        }
        o->p = p;
        o->cap = cap;
    }
    memcpy(o->p + o->len, s, n);
    o->len += n;
    o->p[o->len] = '\0';
}

static void out_str(out_t *o, const char *s) { out_put(o, s, strlen(s)); }

static char *out_finish(out_t *o, size_t *len)
{
    if (o->failed) {
        free(o->p);
        errno = ENOMEM;
        return NULL;
    }
    if (o->p == NULL)
        out_put(o, "", 0);
    if (o->failed) {
        errno = ENOMEM;
        return NULL;
    }
    *len = o->len;
    return o->p;
}

// --- Latin-1

static int valid_utf8(const unsigned char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        unsigned char c = s[i];
        size_t extra;
        unsigned lo = 0x80, hi = 0xBF;
        if (c < 0x80) { i++; continue; }
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) { extra = 2; if (c == 0xE0) lo = 0xA0; if (c == 0xED) hi = 0x9F; }
        else if (c >= 0xF0 && c <= 0xF4) { extra = 3; if (c == 0xF0) lo = 0x90; if (c == 0xF4) hi = 0x8F; }
        else return 0;
        if (i + extra >= n)
            return 0;
        if (s[i + 1] < lo || s[i + 1] > hi)
            return 0;
        for (size_t k = 2; k <= extra; k++)
            if ((s[i + k] & 0xC0) != 0x80)
                return 0;
        i += extra + 1;
    }
    return 1;
}

char *gmd_utf8(const char *raw, size_t len, size_t *out_len)
{
    errno = 0;
    if (valid_utf8((const unsigned char *)raw, len))
        return NULL;
    char *r = malloc(len * 2 + 1);
    if (r == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 0x80) {
            r[n++] = (char)c;
        } else {
            r[n++] = (char)(0xC0 | (c >> 6));
            r[n++] = (char)(0x80 | (c & 0x3F));
        }
    }
    r[n] = '\0';
    *out_len = n;
    return r;
}

// --- text inside a line

// Every ASCII punctuation character escaped, so nothing becomes markup. A
// space at the start or after another space is U+00A0 (Markdown would drop or
// merge it); a single space between words stays, so lines wrap at words.
static void put_text(out_t *o, const char *s, int at_start)
{
    int prev_space = at_start;
    if (*s == '\0' && at_start) {
        out_str(o, NBSP);
        return;
    }
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ') {
            if (prev_space)
                out_str(o, NBSP);
            else
                out_put(o, " ", 1);
            prev_space = 1;
            continue;
        }
        prev_space = 0;
        if (c < 0x20 || c == 0x7f) {
            out_put(o, "?", 1);
            continue;
        }
        if (c < 0x80 && strchr("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", c) != NULL)
            out_put(o, "\\", 1);
        out_put(o, (const char *)&c, 1);
    }
}

// The picture of a type's icon; its alt text is the label without brackets and
// spaces, which a failed icon shows as before.
static void put_icon(out_t *o, char type, const char *label)
{
    char alt[8];
    size_t n = 0;
    for (const char *s = label; *s != '\0' && n < sizeof alt - 1; s++)
        if (*s != '[' && *s != ']' && *s != ' ')
            alt[n++] = *s;
    alt[n] = '\0';
    out_str(o, "![");
    put_text(o, alt, 0);
    out_str(o, "](icon:");
    out_str(o, gicon_name(type));
    out_str(o, ")");
}

// --- pages

char *gmd_menu(const gopher_page_t *p, size_t *len)
{
    out_t o = { 0 };
    for (int i = 0; i < p->n; i++) {
        char label[8];
        char type = p->lines[i].type;
        if (i > 0)
            out_str(&o, "\\\n");
        gopher_type_label(type, label);
        if (type == 'i') {
            if (*gopher_text(p, i) == '\0') {
                out_str(&o, NBSP);   // an empty line still needs something to hold it
                continue;
            }
            // The icon's width (2 cells) and its space, so the text lines up with the others.
            for (int k = 0; k < 3; k++)
                out_str(&o, NBSP);
            put_text(&o, gopher_text(p, i), 1);
            continue;
        }
        put_icon(&o, type, label);
        out_put(&o, " ", 1);
        if (!gopher_selectable(p, i)) {
            put_text(&o, gopher_text(p, i), 0);
            continue;
        }
        gopher_url_t u;
        char url[GOPHER_URL_MAX];
        gopher_line_url(p, i, &u);
        gopher_url_format(&u, url, sizeof url);
        out_put(&o, "[", 1);
        // A link with no text could not be seen: show its address.
        put_text(&o, gopher_text(p, i)[0] != '\0' ? gopher_text(p, i) : url, 1);
        out_str(&o, "](<");
        out_str(&o, url);
        out_str(&o, ">)");
    }
    if (p->n == 0)
        out_str(&o, "*(empty page)*");
    if (p->truncated)
        out_str(&o, "\n\n*(cut at 1 MB)*");
    out_put(&o, "\n", 1);
    return out_finish(&o, len);
}

char *gmd_text(const gopher_page_t *p, size_t *len)
{
    out_t o = { 0 };
    if (p->n == 0) {
        out_str(&o, "*(empty page)*");
    } else {
        // The fence is one backtick longer than the longest run in the text.
        size_t longest = 0;
        for (int i = 0; i < p->n; i++) {
            size_t run = 0;
            for (const char *s = gopher_text(p, i); *s != '\0'; s++) {
                run = *s == '`' ? run + 1 : 0;
                if (run > longest)
                    longest = run;
            }
        }
        size_t fence = longest + 1 < 3 ? 3 : longest + 1;
        for (size_t k = 0; k < fence; k++)
            out_put(&o, "`", 1);
        out_put(&o, "\n", 1);
        for (int i = 0; i < p->n; i++) {
            out_str(&o, gopher_text(p, i));
            out_put(&o, "\n", 1);
        }
        for (size_t k = 0; k < fence; k++)
            out_put(&o, "`", 1);
    }
    if (p->truncated)
        out_str(&o, "\n\n*(cut at 1 MB)*");
    out_put(&o, "\n", 1);
    return out_finish(&o, len);
}

char *gmd_image(const char *name, const char *url, size_t *len)
{
    out_t o = { 0 };
    out_str(&o, "![");
    put_text(&o, name, 1);
    out_str(&o, "](<");
    out_str(&o, url);
    out_str(&o, ">)\n");
    return out_finish(&o, len);
}
