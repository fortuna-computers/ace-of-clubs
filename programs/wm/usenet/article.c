// article: see article.h.
#include "article.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mime.h"

#define NOTE_BINARY "[binary data not shown]"
#define MAX_DEPTH 6                     // nesting of multiparts followed

// ---- finding the parts ------------------------------------------------------------------

const char *article_split(const char *raw, size_t len, size_t *hlen)
{
    for (size_t i = 0; i < len; i++) {
        if (raw[i] != '\n')
            continue;
        // an empty line follows: "\n\n" or "\n\r\n"
        if (i + 1 < len && raw[i + 1] == '\n') {
            *hlen = i + 1;
            return raw + i + 2;
        }
        if (i + 2 < len && raw[i + 1] == '\r' && raw[i + 2] == '\n') {
            *hlen = i + 1;
            return raw + i + 3;
        }
    }
    if (len > 0 && raw[0] == '\n') {                // no headers at all
        *hlen = 0;
        return raw + 1;
    }
    *hlen = len;
    return raw + len;
}

typedef struct {
    char *text;                         // the chosen part, decoded
    size_t natt;
    bool oom;
} walk_t;

static bool valid_utf8(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char c = s[i];
        size_t extra;
        if (c < 0x80)
            extra = 0;
        else if (c >= 0xC2 && c < 0xE0)
            extra = 1;
        else if (c >= 0xE0 && c < 0xF0)
            extra = 2;
        else if (c >= 0xF0 && c < 0xF5)
            extra = 3;
        else
            return false;
        if (i + extra >= n + (extra == 0 ? 1 : 0))
            return false;
        for (size_t k = 1; k <= extra; k++)
            if ((s[i + k] & 0xC0) != 0x80)
                return false;
        i += extra + 1;
    }
    return true;
}

// Bytes in the charset -> malloc'd UTF-8. Unknown or missing charset: valid UTF-8 as it is,
// else Latin-1.
static char *to_utf8(const char *charset, const char *in, size_t len)
{
    char *out = malloc(len * 3 + 4);
    if (out == NULL)
        return NULL;
    bool plain = charset[0] == '\0' || strcasecmp(charset, "utf-8") == 0 || strcasecmp(charset, "us-ascii") == 0;
    if (!plain && mime_to_utf8(charset, in, len, out, len * 3 + 4) >= 0)
        return out;
    if (valid_utf8((const unsigned char *)in, len)) {
        memcpy(out, in, len);
        out[len] = '\0';
        return out;
    }
    if (mime_to_utf8("iso-8859-1", in, len, out, len * 3 + 4) < 0)
        out[0] = '\0';
    return out;
}

static bool is_ci(const char *a, const char *b)
{
    return strcasecmp(a, b) == 0;
}

// Header value of `name`, "" when absent.
static void hdr(const char *h, size_t hl, const char *name, char *out, size_t n)
{
    out[0] = '\0';
    mime_header_get(h, hl, name, out, n);
}

// A leaf part: its bytes decoded and converted when it is the text to show.
static char *decode_leaf(const char *h, size_t hl, const char *body, size_t bl)
{
    char cte[40], ct[300], cs[64];
    hdr(h, hl, "Content-Transfer-Encoding", cte, sizeof cte);
    hdr(h, hl, "Content-Type", ct, sizeof ct);
    if (mime_param(ct, "charset", cs, sizeof cs) < 0)
        cs[0] = '\0';
    uint8_t *raw = NULL;
    size_t rl = bl;
    if (is_ci(cte, "base64")) {
        raw = malloc(bl * 3 / 4 + 8);
        long n = raw != NULL ? mime_b64_decode(body, bl, raw, bl * 3 / 4 + 8) : 0;
        rl = n < 0 ? 0 : (size_t)n;                 // a broken body shows as empty
    } else if (is_ci(cte, "quoted-printable")) {
        raw = malloc(bl + 1);
        size_t used;
        rl = raw != NULL ? mime_qp_decode(body, bl, raw, bl + 1, &used) : 0;
    } else {
        raw = malloc(bl + 1);
        if (raw != NULL)
            memcpy(raw, body, bl);
    }
    if (raw == NULL)
        return NULL;
    char *t = to_utf8(cs, (const char *)raw, rl);
    free(raw);
    return t;
}

static void walk(walk_t *w, const char *h, size_t hl, const char *body, size_t bl, int depth, bool count)
{
    char ct[300], disp[80], type[80];
    hdr(h, hl, "Content-Type", ct, sizeof ct);
    hdr(h, hl, "Content-Disposition", disp, sizeof disp);
    size_t tl = strcspn(ct, "; \t");
    snprintf(type, sizeof type, "%.*s", (int)(tl < sizeof type - 1 ? tl : sizeof type - 1), ct);

    char boundary[200];
    if (strncasecmp(type, "multipart/", 10) == 0 && depth < MAX_DEPTH &&
        mime_param(ct, "boundary", boundary, sizeof boundary) > 0) {
        bool alt = is_ci(type, "multipart/alternative");
        size_t bn = strlen(boundary);
        const char *p = body, *end = body + bl;
        const char *part = NULL;                    // start of the current part
        while (p < end) {
            const char *eol = memchr(p, '\n', (size_t)(end - p));
            const char *next = eol != NULL ? eol + 1 : end;
            size_t ll = (size_t)((eol != NULL ? eol : end) - p);
            if (ll > 0 && p[ll - 1] == '\r')
                ll--;
            bool delim = ll >= bn + 2 && p[0] == '-' && p[1] == '-' && memcmp(p + 2, boundary, bn) == 0;
            bool closing = delim && ll >= bn + 4 && p[bn + 2] == '-' && p[bn + 3] == '-';
            if (delim) {
                if (part != NULL) {
                    size_t pl = (size_t)(p - part);
                    if (pl > 0 && part[pl - 1] == '\n')            // the line break belongs to the delimiter
                        pl -= pl > 1 && part[pl - 2] == '\r' ? 2 : 1;
                    size_t phl;
                    const char *pb = article_split(part, pl, &phl);
                    walk(w, part, phl, pb, (size_t)(part + pl - pb), depth + 1, count && !alt);
                }
                part = closing ? NULL : next;
                if (closing)
                    break;
            }
            p = next;
        }
        if (part != NULL) {                         // no closing delimiter: the last part runs to the end
            size_t pl = (size_t)(end - part);
            size_t phl;
            const char *pb = article_split(part, pl, &phl);
            walk(w, part, phl, pb, (size_t)(part + pl - pb), depth + 1, count && !alt);
        }
        return;
    }
    bool text = type[0] == '\0' || is_ci(type, "text/plain") || strncasecmp(type, "multipart/", 10) == 0;   // a multipart we cannot split is read as text
    bool attachment = strncasecmp(disp, "attachment", 10) == 0;
    if (text && !attachment && w->text == NULL) {
        w->text = decode_leaf(h, hl, body, bl);
        if (w->text == NULL)
            w->oom = true;
    } else if (count) {
        w->natt++;
    }
}

// ---- binary blocks ----------------------------------------------------------------------

static bool starts(const char *p, size_t n, const char *prefix)
{
    size_t l = strlen(prefix);
    return n >= l && memcmp(p, prefix, l) == 0;
}

// "begin 644 name"
static bool uu_begin(const char *p, size_t n)
{
    return n >= 11 && starts(p, n, "begin ") && isdigit((unsigned char)p[6]) && isdigit((unsigned char)p[7]) &&
           isdigit((unsigned char)p[8]) && p[9] == ' ';
}

// Replaces each yEnc or uuencode block by NOTE_BINARY, in place (the result is never longer
// than a block of at least that size; a shorter one grows the text, so it works on a copy).
static char *hide_binary(char *text)
{
    size_t n = strlen(text);
    char *out = malloc(n + sizeof NOTE_BINARY + 2);
    if (out == NULL)
        return NULL;
    size_t o = 0;
    const char *p = text, *end = text + n;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        const char *next = eol != NULL ? eol + 1 : end;
        size_t ll = (size_t)((eol != NULL ? eol : end) - p);
        size_t tl = ll > 0 && p[ll - 1] == '\r' ? ll - 1 : ll;
        bool yenc = starts(p, tl, "=ybegin ");
        bool uu = !yenc && uu_begin(p, tl);
        if (!yenc && !uu) {
            memcpy(out + o, p, (size_t)(next - p));
            o += (size_t)(next - p);
            p = next;
            continue;
        }
        // skip to the end line (inclusive), or to the end of the text
        while (next < end) {
            const char *e2 = memchr(next, '\n', (size_t)(end - next));
            const char *n2 = e2 != NULL ? e2 + 1 : end;
            size_t l2 = (size_t)((e2 != NULL ? e2 : end) - next);
            if (l2 > 0 && next[l2 - 1] == '\r')
                l2--;
            bool done = yenc ? starts(next, l2, "=yend") : (l2 == 3 && memcmp(next, "end", 3) == 0);
            next = n2;
            if (done)
                break;
        }
        memcpy(out + o, NOTE_BINARY "\n", sizeof NOTE_BINARY);
        o += sizeof NOTE_BINARY;
        p = next;
    }
    out[o] = '\0';
    free(text);
    return out;
}

char *article_text(const char *raw, size_t len, size_t *nattach)
{
    size_t hl;
    const char *body = article_split(raw, len, &hl);
    walk_t w = { 0 };
    walk(&w, raw, hl, body, (size_t)(raw + len - body), 0, true);
    if (nattach != NULL)
        *nattach = w.natt;
    if (w.oom) {
        errno = ENOMEM;
        return NULL;
    }
    char *t = w.text != NULL ? w.text : strdup("");
    if (t != NULL)
        t = hide_binary(t);
    if (t == NULL)
        errno = ENOMEM;
    return t;
}

// ---- Markdown ---------------------------------------------------------------------------

typedef struct {
    char *p;
    size_t len, cap;
    bool fail;
} out_t;

static void put(out_t *o, const char *s, size_t n)
{
    if (o->fail)
        return;
    if (o->len + n + 1 > o->cap) {
        size_t cap = o->cap != 0 ? o->cap : 1024;
        while (o->len + n + 1 > cap)
            cap *= 2;
        char *q = realloc(o->p, cap);
        if (q == NULL) {
            o->fail = true;
            return;
        }
        o->p = q;
        o->cap = cap;
    }
    memcpy(o->p + o->len, s, n);
    o->len += n;
    o->p[o->len] = '\0';
}

static void puts_(out_t *o, const char *s)
{
    put(o, s, strlen(s));
}

// A run of text with every ASCII punctuation character escaped (CommonMark allows it for all of
// them). Control characters other than the tab are dropped.
static void escape(out_t *o, const char *s, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        unsigned char c = (unsigned char)s[k];
        if (c < 0x20 && c != '\t')
            continue;
        if (c < 0x80 && ispunct(c))
            put(o, "\\", 1);
        put(o, s + k, 1);
    }
}

typedef struct { const char *p; size_t n; int depth; bool blank; } line_t;

// Reads the line at p: its quote depth ("> >" counts 2), the text after the markers with the
// blanks around it cut. Returns the start of the next line.
static const char *read_line(const char *p, const char *end, line_t *l)
{
    const char *eol = memchr(p, '\n', (size_t)(end - p));
    const char *next = eol != NULL ? eol + 1 : end;
    const char *e = eol != NULL ? eol : end;
    l->depth = 0;
    const char *q = p;
    for (;;) {
        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        if (q < e && *q == '>') {
            l->depth++;
            q++;
        } else {
            break;
        }
    }
    while (e > q && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
        e--;
    l->p = q;
    l->n = (size_t)(e - q);
    l->blank = l->n == 0;
    return next;
}

static void render_text(out_t *o, const char *text, size_t n)
{
    const char *p = text, *end = text + n;
    line_t cur, nxt;
    bool have = p < end;
    if (have)
        p = read_line(p, end, &cur);
    while (have) {
        for (int d = 0; d < cur.depth; d++)
            puts_(o, ">");
        if (cur.depth > 0 && !cur.blank)
            puts_(o, " ");
        escape(o, cur.p, cur.n);
        have = p < end;
        if (have)
            p = read_line(p, end, &nxt);
        if (!have) {
            puts_(o, "\n");
            break;
        }
        if (!cur.blank && !nxt.blank && nxt.depth == cur.depth)
            puts_(o, "\\\n");                       // a hard break inside one paragraph
        else if (!cur.blank && !nxt.blank)
            puts_(o, "\n\n");                       // the quote level changes
        else
            puts_(o, "\n");
        cur = nxt;
    }
}

static const char *const HEADERS[] = { "From", "Date", "Newsgroups", "Subject" };

char *article_render(const char *raw, size_t len)
{
    size_t hl;
    article_split(raw, len, &hl);
    size_t natt = 0;
    char *text = article_text(raw, len, &natt);
    if (text == NULL)
        return NULL;
    out_t o = { 0 };
    for (size_t i = 0; i < sizeof HEADERS / sizeof HEADERS[0]; i++) {
        char v[1024], d[1024];
        if (mime_header_get(raw, hl, HEADERS[i], v, sizeof v) <= 0)
            continue;
        mime_decode_words(v, d, sizeof d);
        if (o.len > 0)   // a hard break between lines, never after the last: Markdown would show it
            puts_(&o, "\\\n");
        puts_(&o, "**");
        puts_(&o, HEADERS[i]);
        puts_(&o, ":** ");
        escape(&o, d, strlen(d));
    }
    if (natt > 0) {
        char note[64];
        snprintf(note, sizeof note, "[%zu attachment%s not shown]", natt, natt == 1 ? "" : "s");
        if (o.len > 0)
            puts_(&o, "\\\n");
        escape(&o, note, strlen(note));
    }
    puts_(&o, "\n\n---\n\n");
    size_t n = strlen(text);
    bool cut = n > ARTICLE_TEXT_MAX;
    if (cut) {
        n = ARTICLE_TEXT_MAX;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)
            n--;
    }
    render_text(&o, text, n);
    if (cut)
        puts_(&o, "\n\n*(The article is longer: the rest is not shown.)*\n");
    free(text);
    if (o.fail) {
        free(o.p);
        errno = ENOMEM;
        return NULL;
    }
    return o.p;
}
