// rss: OPML (feed lists) reading and writing. See rss.h and doc/developer/lib-rss.md.
// Shares nothing with rss.c but the way yxml is set up.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "rss.h"
#include "yxml.h"

#define YSTACK 512
#define FIELD_MAX 4096      // bytes kept of one attribute value
#define MAX_OUTLINES 5000   // a list longer than this is not a feed list we can hold

typedef struct { char s[FIELD_MAX]; size_t n; } field;

typedef struct {
    rss_outline *v;
    int n, cap;
    field url, title, text;
    field *cur;             // the attribute being read, NULL for the others
    bool pending;           // an <outline> start tag is still being read
    bool oom;
} ctx;

static void field_add(field *f, const char *d)
{
    size_t k = strlen(d);
    if (k > FIELD_MAX - 1 - f->n)
        k = FIELD_MAX - 1 - f->n;
    memcpy(f->s + f->n, d, k);
    f->n += k;
    f->s[f->n] = '\0';
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}

// The start tag of an <outline> is complete: keep it when it has an xmlUrl.
static void outline_done(ctx *c)
{
    if (!c->pending)
        return;
    c->pending = false;
    if (c->url.n > 0) {
        if (c->n == c->cap) {
            int cap = c->cap ? c->cap * 2 : 16;
            rss_outline *v = realloc(c->v, (size_t)cap * sizeof *v);
            if (!v) {
                c->oom = true;
                return;
            }
            c->v = v;
            c->cap = cap;
        }
        const field *t = c->title.n > 0 ? &c->title : &c->text;
        rss_outline *o = &c->v[c->n];
        o->url = dup_str(c->url.s);
        o->title = dup_str(t->s);
        if (!o->url || !o->title) {
            free(o->url);
            free(o->title);
            c->oom = true;
            return;
        }
        c->n++;
    }
}

void rss_opml_free(rss_outline *o, int n)
{
    if (!o)
        return;
    for (int i = 0; i < n; i++) {
        free(o[i].url);
        free(o[i].title);
    }
    free(o);
}

static void set_err(char *err, size_t size, const char *fmt, const char *a, unsigned line)
{
    if (err && size > 0)
        snprintf(err, size, fmt, line, a);
}

int rss_opml_parse(const char *text, size_t len, rss_outline **out, int *n,
                   char *err, size_t err_size)
{
    if (err && err_size > 0)
        err[0] = '\0';
    *out = NULL;
    *n = 0;
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {   // a byte order mark
        text += 3;
        len -= 3;
    }
    yxml_t *x = malloc(sizeof *x + YSTACK);
    ctx *c = calloc(1, sizeof *c);
    if (!x || !c) {
        free(x);
        free(c);
        errno = ENOMEM;
        return -1;
    }
    yxml_init(x, (char *)(x + 1), YSTACK);
    int depth = 0, rc = 0;
    const char *bad = NULL;
    for (size_t i = 0; i < len && !bad && !c->oom && rc == 0; i++) {
        yxml_ret_t r = yxml_parse(x, (unsigned char)text[i]);
        switch (r) {
        case YXML_OK:
            break;
        case YXML_ELEMSTART:
            outline_done(c);
            if (depth == 0 && strcasecmp(x->elem, "opml") != 0) {
                if (err && err_size > 0)
                    snprintf(err, err_size, "not OPML (root <%s>)", x->elem);
                rc = -2;
                break;
            }
            depth++;
            if (depth >= 2 && strcasecmp(x->elem, "outline") == 0) {
                c->pending = true;
                c->url.n = c->title.n = c->text.n = 0;
                c->url.s[0] = c->title.s[0] = c->text.s[0] = '\0';
            }
            break;
        case YXML_ATTRSTART:
            c->cur = NULL;
            if (c->pending) {
                if (strcasecmp(x->attr, "xmlUrl") == 0) c->cur = &c->url;
                else if (strcasecmp(x->attr, "title") == 0) c->cur = &c->title;
                else if (strcasecmp(x->attr, "text") == 0) c->cur = &c->text;
            }
            break;
        case YXML_ATTRVAL:
            if (c->cur)
                field_add(c->cur, x->data);
            break;
        case YXML_ATTREND:
            c->cur = NULL;
            break;
        case YXML_ELEMEND:
            outline_done(c);
            depth--;
            break;
        case YXML_ESYN: bad = "syntax error"; break;
        case YXML_ECLOSE: bad = "end tag does not match its start tag"; break;
        case YXML_ESTACK: bad = "elements nested too deeply or names too long"; break;
        case YXML_EREF: bad = "unknown entity or bad character reference"; break;
        case YXML_EEOF: bad = "unexpected end of file"; break;
        default:    // content, processing instructions: nothing to keep
            outline_done(c);
            break;
        }
        if (c->n >= MAX_OUTLINES)
            break;
    }
    if (!bad && !c->oom && rc == 0 && yxml_eof(x) != YXML_OK)
        bad = "unexpected end of file";
    if (c->oom) {
        rc = -1;
        errno = ENOMEM;
    } else if (rc == -2) {
        rc = -1;
        errno = EBADMSG;
    } else if (bad) {
        set_err(err, err_size, "line %u: %s", bad, (unsigned)x->line);
        rc = -1;
        errno = EBADMSG;
    }
    if (rc == 0) {
        *out = c->v;
        *n = c->n;
    } else {
        rss_opml_free(c->v, c->n);
    }
    free(x);
    free(c);
    return rc;
}

// ---- Writing ------------------------------------------------------------------------------------

typedef struct { char *p; size_t n, cap; bool oom; } out_buf;

static void put(out_buf *b, const char *d, size_t k)
{
    if (b->oom)
        return;
    if (b->n + k + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + k + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (!p) {
            b->oom = true;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, d, k);
    b->n += k;
    b->p[b->n] = '\0';
}

static void put_str(out_buf *b, const char *s) { put(b, s, strlen(s)); }

// An attribute value: the five characters XML needs, and the whitespace an attribute parser
// would fold into a space.
static void put_escaped(out_buf *b, const char *s)
{
    for (; *s; s++) {
        switch (*s) {
        case '&': put_str(b, "&amp;"); break;
        case '<': put_str(b, "&lt;"); break;
        case '>': put_str(b, "&gt;"); break;
        case '"': put_str(b, "&quot;"); break;
        case '\n': put_str(b, "&#10;"); break;
        case '\r': put_str(b, "&#13;"); break;
        case '\t': put_str(b, "&#9;"); break;
        default: put(b, s, 1);
        }
    }
}

char *rss_opml_write(const rss_outline *o, int n, const char *title, size_t *len)
{
    out_buf b = {0};
    put_str(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<opml version=\"2.0\">\n<head><title>");
    // Element text: the same escapes serve (quotes and newlines are legal there too).
    put_escaped(&b, title ? title : "");
    put_str(&b, "</title></head>\n<body>\n");
    for (int i = 0; i < n; i++) {
        const char *t = o[i].title && o[i].title[0] ? o[i].title : o[i].url;
        put_str(&b, "<outline type=\"rss\" text=\"");
        put_escaped(&b, t);
        put_str(&b, "\" title=\"");
        put_escaped(&b, t);
        put_str(&b, "\" xmlUrl=\"");
        put_escaped(&b, o[i].url);
        put_str(&b, "\"/>\n");
    }
    put_str(&b, "</body>\n</opml>\n");
    if (b.oom) {
        free(b.p);
        errno = ENOMEM;
        return NULL;
    }
    if (len)
        *len = b.n;
    return b.p;
}
