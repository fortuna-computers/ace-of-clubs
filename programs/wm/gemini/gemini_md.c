// gemini_md.c: see gemini_md.h.
#include "gemini_md.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gemini_resp.h"
#include "gemini_text.h"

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

// The body as UTF-8: a malloc'd copy when it had to be converted from Latin-1 (*owned), else
// body itself. NULL and ENOMEM.
static const char *as_utf8(const char *body, size_t len, size_t *out_len, char **owned)
{
    *owned = NULL;
    *out_len = len;
    if (valid_utf8((const unsigned char *)body, len))
        return body;
    char *r = malloc(len * 2 + 1);
    if (r == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)body[i];
        if (c < 0x80) {
            r[n++] = (char)c;
        } else {
            r[n++] = (char)(0xC0 | (c >> 6));
            r[n++] = (char)(0x80 | (c & 0x3F));
        }
    }
    r[n] = '\0';
    *owned = r;
    *out_len = n;
    return r;
}

// --- text inside a line

// Every ASCII punctuation character escaped, so nothing becomes markup. A space at the start or
// after another space is U+00A0 (Markdown would drop or merge it); a single space between words
// stays, so lines wrap at words. n bytes of s.
static void put_text(out_t *o, const char *s, size_t n, int at_start)
{
    int prev_space = at_start;
    if (n == 0 && at_start) {
        out_str(o, NBSP);
        return;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == ' ' || c == '\t') {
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

// A link destination in <...>: what would end it or break it is percent-encoded.
static void put_dest(out_t *o, const char *s, size_t n)
{
    static const char hex[] = "0123456789ABCDEF";
    out_put(o, "<", 1);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c <= 0x20 || c == 0x7f || c == '<' || c == '>' || c == '\\') {
            char enc[3] = { '%', hex[c >> 4], hex[c & 15] };
            out_put(o, enc, 3);
        } else {
            out_put(o, (const char *)&c, 1);
        }
    }
    out_put(o, ">", 1);
}

// The longest run of backticks in the body: a fence one longer holds any line of it.
static size_t longest_ticks(const char *s, size_t n)
{
    size_t run = 0, longest = 0;
    for (size_t i = 0; i < n; i++) {
        run = s[i] == '`' ? run + 1 : 0;
        if (run > longest)
            longest = run;
    }
    return longest;
}

static void put_fence(out_t *o, size_t fence)
{
    for (size_t k = 0; k < fence; k++)
        out_put(o, "`", 1);
}

// --- pages

static void put_link(out_t *o, const gt_line *l, const gemini_url_t *base)
{
    char dest[2200], scheme[16];
    size_t dest_len;
    if (l->url_len < sizeof dest && base != NULL) {
        char ref[2200];
        memcpy(ref, l->url, l->url_len);
        ref[l->url_len] = '\0';
        if (gemini_url_resolve(base, ref, dest, sizeof dest) != 0)
            snprintf(dest, sizeof dest, "%s", ref);
    } else {
        snprintf(dest, sizeof dest, "%.*s", (int)(l->url_len < sizeof dest ? l->url_len : sizeof dest - 1), l->url);
    }
    dest_len = strlen(dest);
    out_put(o, "[", 1);
    // A link with no text could not be seen: show its address.
    if (l->text_len > 0)
        put_text(o, l->text, l->text_len, 1);
    else
        put_text(o, dest, dest_len, 1);
    if (gemini_url_scheme(dest, scheme, sizeof scheme) != NULL && strcmp(scheme, "gemini") != 0) {
        out_str(o, " (");
        put_text(o, scheme, strlen(scheme), 0);
        out_str(o, ")");
    }
    out_str(o, "](");
    put_dest(o, dest, dest_len);
    out_str(o, ")");
}

char *gmd_page(const char *body, size_t len, const gemini_url_t *base, size_t *md_len)
{
    char *owned;
    const char *text = as_utf8(body, len, &len, &owned);
    if (text == NULL)
        return NULL;
    out_t o = { 0 };
    size_t fence = longest_ticks(text, len) + 1;
    if (fence < 3)
        fence = 3;
    gt_state st = { 0 };
    gt_line l;
    const char *p = text, *end = text + len;
    gt_kind prev = GT_TEXT;
    int first = 1;
    while (gemini_text_next(&st, &p, end, &l)) {
        if (l.kind == GT_PRE_START) {
            if (!first)
                out_str(&o, "\n\n");
            put_fence(&o, fence);
            out_put(&o, "\n", 1);
            prev = GT_PRE_START;
            first = 0;
            continue;
        }
        if (l.kind == GT_PRE) {
            out_put(&o, l.text, l.text_len);
            out_put(&o, "\n", 1);
            continue;
        }
        if (l.kind == GT_PRE_END) {
            put_fence(&o, fence);
            prev = GT_PRE_END;
            continue;
        }
        if (!first) {
            // Items make one list; quotes one quote block (">" between lines keeps each its own
            // paragraph); every other line is a paragraph.
            if (l.kind == GT_ITEM && prev == GT_ITEM)
                out_put(&o, "\n", 1);
            else if (l.kind == GT_QUOTE && prev == GT_QUOTE)
                out_str(&o, "\n>\n");
            else
                out_str(&o, "\n\n");
        }
        first = 0;
        prev = l.kind;
        switch (l.kind) {
        case GT_H1: out_str(&o, "# "); put_text(&o, l.text, l.text_len, 0); break;
        case GT_H2: out_str(&o, "## "); put_text(&o, l.text, l.text_len, 0); break;
        case GT_H3: out_str(&o, "### "); put_text(&o, l.text, l.text_len, 0); break;
        case GT_ITEM: out_str(&o, "- "); put_text(&o, l.text, l.text_len, 0); break;
        case GT_QUOTE: out_str(&o, "> "); put_text(&o, l.text, l.text_len, 0); break;
        case GT_LINK: put_link(&o, &l, base); break;
        default: put_text(&o, l.text, l.text_len, 1); break;   // GT_TEXT; a blank line is one NBSP
        }
    }
    if (first)
        out_str(&o, "*(empty page)*");
    out_put(&o, "\n", 1);
    free(owned);
    return out_finish(&o, md_len);
}

char *gmd_plain(const char *body, size_t len, size_t *md_len)
{
    char *owned;
    const char *text = as_utf8(body, len, &len, &owned);
    if (text == NULL)
        return NULL;
    out_t o = { 0 };
    if (len == 0) {
        out_str(&o, "*(empty page)*");
    } else {
        size_t fence = longest_ticks(text, len) + 1;
        put_fence(&o, fence < 3 ? 3 : fence);
        out_put(&o, "\n", 1);
        out_put(&o, text, len);
        if (text[len - 1] != '\n')
            out_put(&o, "\n", 1);
        put_fence(&o, fence < 3 ? 3 : fence);
    }
    out_put(&o, "\n", 1);
    free(owned);
    return out_finish(&o, md_len);
}

char *gmd_notice(const char *title, const char *text, const char *url, size_t *md_len)
{
    out_t o = { 0 };
    out_str(&o, "# ");
    put_text(&o, title, strlen(title), 0);
    if (text[0] != '\0') {
        out_str(&o, "\n\n");
        put_text(&o, text, strlen(text), 1);
    }
    out_str(&o, "\n\n");
    put_text(&o, url, strlen(url), 1);
    out_put(&o, "\n", 1);
    return out_finish(&o, md_len);
}

char *gmd_error(int status, const char *meta, const char *url, size_t *md_len)
{
    char title[96];
    snprintf(title, sizeof title, "%d %s", status, gemini_status_text(status));
    out_t o = { 0 };
    out_str(&o, "# ");
    put_text(&o, title, strlen(title), 0);
    if (meta[0] != '\0') {
        out_str(&o, "\n\n");
        put_text(&o, meta, strlen(meta), 1);
    }
    if (status / 10 == 6) {
        out_str(&o, "\n\n");
        put_text(&o, "Client certificates are not supported.", strlen("Client certificates are not supported."), 1);
    }
    out_str(&o, "\n\n");
    put_text(&o, url, strlen(url), 1);
    out_put(&o, "\n", 1);
    return out_finish(&o, md_len);
}

char *gmd_image(const char *name, const char *url, size_t *md_len)
{
    out_t o = { 0 };
    out_str(&o, "![");
    put_text(&o, name, strlen(name), 1);
    out_str(&o, "](");
    put_dest(&o, url, strlen(url));
    out_str(&o, ")\n");
    return out_finish(&o, md_len);
}

bool gmd_title(const char *md, size_t md_len, char *out, size_t size)
{
    bool fenced = false;
    size_t i = 0;
    out[0] = '\0';
    while (i < md_len) {
        const char *line = md + i;
        size_t n = 0;
        while (i + n < md_len && line[n] != '\n')
            n++;
        i += n + 1;
        if (n >= 3 && strncmp(line, "```", 3) == 0) {   // a pre block's lines are not headings
            fenced = !fenced;
            continue;
        }
        if (fenced || n < 3 || line[0] != '#')
            continue;
        size_t h = 0;
        while (h < n && line[h] == '#')
            h++;
        if (h > 3 || h >= n || line[h] != ' ')
            continue;
        size_t k = 0;
        for (size_t j = h + 1; j < n && k + 1 < size; j++) {
            if (line[j] == '\\' && j + 1 < n)   // put_text's escapes
                j++;
            out[k++] = line[j];
        }
        while (k > 0 && out[k - 1] == ' ')
            k--;
        out[k] = '\0';
        if (k > 0)
            return true;
    }
    return false;
}
