// wiki_clean.c: see wiki_clean.h.
#include "wiki_clean.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ---- Output buffer ------------------------------------------------------------------------------

typedef struct { char *p; size_t n, cap; bool bad; } buf;

static void put(buf *b, const char *s, size_t n)
{
    if (b->bad || n == 0)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap * 2;
        while (cap < b->n + n + 1)
            cap *= 2;
        char *q = realloc(b->p, cap);
        if (q == NULL) {
            b->bad = true;
            return;
        }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

// ---- Tags ---------------------------------------------------------------------------------------

typedef struct {
    const char *start, *end;   // "<" ... one past ">"
    bool closing, selfclose;
    char name[16];             // lower case, truncated
} tag;

static bool is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

// Read the tag at s (a '<'; s < end). false: not a tag (a stray '<') or it never ends.
static bool read_tag(const char *s, const char *end, tag *t)
{
    memset(t, 0, sizeof *t);
    t->start = s;
    const char *p = s + 1;
    if (p < end && *p == '/') {
        t->closing = true;
        p++;
    }
    size_t n = 0;
    while (p < end && (isalnum((unsigned char)*p) || *p == '-' || *p == ':')) {
        if (n + 1 < sizeof t->name)
            t->name[n++] = (char)tolower((unsigned char)*p);
        p++;
    }
    if (n == 0)
        return false;
    char quote = 0;
    for (; p < end; p++) {
        if (quote != 0) {
            if (*p == quote)
                quote = 0;
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '>') {
            t->end = p + 1;
            t->selfclose = p[-1] == '/';
            return true;
        }
    }
    return false;
}

typedef struct { const char *name, *val; size_t nlen, vlen; } attr;

// The next attribute of t from *cur (start at t->start + 1 + name; see first_attr); false at the end.
static bool next_attr(const tag *t, const char **cur, attr *a)
{
    const char *p = *cur, *end = t->end - 1;   // before '>'
    while (p < end && (is_ws(*p) || *p == '/'))
        p++;
    if (p >= end)
        return false;
    a->name = p;
    while (p < end && !is_ws(*p) && *p != '=' && *p != '/')
        p++;
    a->nlen = (size_t)(p - a->name);
    while (p < end && is_ws(*p))
        p++;
    a->val = p;
    a->vlen = 0;
    if (p < end && *p == '=') {
        p++;
        while (p < end && is_ws(*p))
            p++;
        if (p < end && (*p == '"' || *p == '\'')) {
            char q = *p++;
            a->val = p;
            while (p < end && *p != q)
                p++;
            a->vlen = (size_t)(p - a->val);
            if (p < end)
                p++;
        } else {
            a->val = p;
            while (p < end && !is_ws(*p))
                p++;
            a->vlen = (size_t)(p - a->val);
        }
    } else {
        a->val = p;
    }
    *cur = p;
    return a->nlen > 0;
}

static const char *first_attr(const tag *t)
{
    const char *p = t->start + 1 + (t->closing ? 1 : 0);
    while (p < t->end && (isalnum((unsigned char)*p) || *p == '-' || *p == ':'))
        p++;
    return p;
}

// The value of attribute name in t (NULL when missing).
static const char *attr_of(const tag *t, const char *name, size_t *vlen)
{
    const char *cur = first_attr(t);
    attr a;
    while (next_attr(t, &cur, &a))
        if (a.nlen == strlen(name) && strncasecmp(a.name, name, a.nlen) == 0) {
            *vlen = a.vlen;
            return a.val;
        }
    return NULL;
}

// Does the class list val (vlen) hold the class cls?
static bool has_class(const char *val, size_t vlen, const char *cls)
{
    size_t cl = strlen(cls);
    size_t i = 0;
    while (i < vlen) {
        while (i < vlen && is_ws(val[i]))
            i++;
        size_t s = i;
        while (i < vlen && !is_ws(val[i]))
            i++;
        if (i - s == cl && strncmp(val + s, cls, cl) == 0)
            return true;
    }
    return false;
}

static bool tag_has_class(const tag *t, const char *cls)
{
    size_t vl;
    const char *v = attr_of(t, "class", &vl);
    return v != NULL && has_class(v, vl, cls);
}

static bool is_void(const char *name)
{
    static const char *const v[] = { "br", "img", "link", "meta", "hr", "input", "wbr", "source", "area", "col" };
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++)
        if (strcmp(name, v[i]) == 0)
            return true;
    return false;
}

// The first tag at or after s (before end); false when there is none.
static bool find_tag(const char *s, const char *end, tag *t)
{
    while (s < end) {
        const char *lt = memchr(s, '<', (size_t)(end - s));
        if (lt == NULL)
            return false;
        if (end - lt >= 4 && strncmp(lt, "<!--", 4) == 0) {
            const char *c = strstr(lt + 4, "-->");   // html is NUL-terminated
            if (c == NULL || c >= end)
                return false;
            s = c + 3;
            continue;
        }
        if (read_tag(lt, end, t))
            return true;
        s = lt + 1;
    }
    return false;
}

// One past the end tag matching the start tag t (same name nested), NULL when it is not found.
static const char *find_end(const tag *t, const char *end)
{
    int depth = 1;
    tag u;
    const char *s = t->end;
    while (find_tag(s, end, &u)) {
        s = u.end;
        if (strcmp(u.name, t->name) != 0 || u.selfclose)
            continue;
        if (!u.closing)
            depth++;
        else if (--depth == 0)
            return u.end;
    }
    return NULL;
}

// ---- What to drop -------------------------------------------------------------------------------

static const char *const drop_class[] = {
    "mw-editsection", "reflist", "references", "mw-references-wrap", "navbox", "vertical-navbox",
    "navbox-styles", "metadata", "ambox", "noprint", "mw-empty-elt", "sistersitebox",
};

static bool drop_element(const tag *t)
{
    if (strcmp(t->name, "style") == 0 || strcmp(t->name, "script") == 0 || strcmp(t->name, "link") == 0)
        return true;
    size_t vl;
    const char *v = attr_of(t, "class", &vl);
    if (v == NULL)
        return false;
    for (size_t i = 0; i < sizeof drop_class / sizeof drop_class[0]; i++)
        if (has_class(v, vl, drop_class[i]))
            return true;
    return strcmp(t->name, "sup") == 0 && has_class(v, vl, "reference");
}

static const char *const drop_section_en[] = {
    "References", "Notes", "External links", "Further reading", "Bibliography", "Sources", "Citations", NULL,
};
static const char *const drop_section_pt[] = {
    "Referências", "Notas", "Ligações externas", "Bibliografia", "Leitura adicional", "Fontes", NULL,
};

// A level-2 heading starts here: the wrapper div (new skins) or a bare h2.
static bool is_h2(const tag *t)
{
    if (t->closing)
        return false;
    return strcmp(t->name, "h2") == 0 || (strcmp(t->name, "div") == 0 && tag_has_class(t, "mw-heading2"));
}

// The text of [s, e) without tags, trimmed, into out.
static void plain(const char *s, const char *e, char *out, size_t size)
{
    size_t n = 0;
    bool in_tag = false;
    for (; s < e; s++) {
        if (in_tag)
            in_tag = *s != '>';
        else if (*s == '<')
            in_tag = true;
        else if (n + 1 < size && !(n == 0 && is_ws(*s)))
            out[n++] = *s;
    }
    while (n > 0 && is_ws(out[n - 1]))
        n--;
    out[n] = '\0';
}

static bool section_dropped(const char *text, const char *lang)
{
    const char *const *l = strcmp(lang, "pt") == 0 ? drop_section_pt : drop_section_en;
    for (; *l != NULL; l++)
        if (strcasecmp(text, *l) == 0)
            return true;
    return false;
}

bool wiki_clean_drops_section(const char *heading, const char *lang)
{
    return section_dropped(heading, lang);
}

// Where the level-2 section whose heading ends at s stops: the next level-2 heading, the close
// of an enclosing element, or end.
static const char *section_end(const char *s, const char *end)
{
    tag t;
    int depth = 0;
    while (find_tag(s, end, &t)) {
        if (depth == 0 && is_h2(&t))
            return t.start;
        s = t.end;
        if (t.selfclose || is_void(t.name))
            continue;
        if (!t.closing)
            depth++;
        else if (--depth < 0)
            return t.start;
    }
    return end;
}

// ---- Copying ------------------------------------------------------------------------------------

// Copy the tag, with protocol-relative src/href/srcset URLs ("//host") made https.
static void put_tag(buf *b, const tag *t)
{
    const char *done = t->start;
    const char *cur = first_attr(t);
    attr a;
    while (next_attr(t, &cur, &a)) {
        bool url = (a.nlen == 3 && strncasecmp(a.name, "src", 3) == 0)
                   || (a.nlen == 4 && strncasecmp(a.name, "href", 4) == 0);
        bool set = a.nlen == 6 && strncasecmp(a.name, "srcset", 6) == 0;
        if (!url && !set)
            continue;
        for (size_t i = 0; i + 1 < a.vlen; i++) {
            bool at_start = i == 0;
            if (set && !at_start) {
                size_t j = i;
                while (j > 0 && is_ws(a.val[j - 1]))
                    j--;
                at_start = j > 0 && a.val[j - 1] == ',';
            }
            if (!(at_start && a.val[i] == '/' && a.val[i + 1] == '/'))
                continue;
            put(b, done, (size_t)(a.val + i - done));
            put(b, "https:", 6);
            done = a.val + i;
            if (url)
                break;
        }
    }
    put(b, done, (size_t)(t->end - done));
}

// The picture source for an img whose 1x width is w (px): the widest srcset candidate whose width
// (w * its "Nx", or its "Nw") is at most WIKI_IMG_MAX_W, with its length in *len; NULL when none
// fits or the srcset has no usable candidate (the caller keeps src).
static const char *pick_srcset(const char *set, size_t slen, int w, size_t *len)
{
    const char *best = NULL;
    double best_w = 0;
    const char *p = set, *end = set + slen;
    while (p < end) {
        while (p < end && (is_ws(*p) || *p == ','))
            p++;
        const char *url = p;
        while (p < end && !is_ws(*p))
            p++;
        size_t ul = (size_t)(p - url);
        while (ul > 0 && url[ul - 1] == ',')   // "url," with no descriptor
            ul--;
        while (p < end && is_ws(*p))
            p++;
        const char *d = p;
        while (p < end && *p != ',')
            p++;
        size_t dl = (size_t)(p - d);
        while (dl > 0 && is_ws(d[dl - 1]))
            dl--;
        if (ul == 0 || dl == 0 || dl >= 16)
            continue;
        char num[16];
        memcpy(num, d, dl);
        num[dl - 1] = '\0';   // the unit's letter
        double v = atof(num);
        double cw = d[dl - 1] == 'x' ? v * w : d[dl - 1] == 'w' ? v : 0;
        if (cw > 0 && cw <= WIKI_IMG_MAX_W && cw > best_w) {
            best = url;
            best_w = cw;
            *len = ul;
        }
    }
    return best;
}

// An img with a srcset: the same tag with src set to the picture to fetch and no srcset.
static void put_img(buf *b, const tag *t)
{
    size_t sl = 0, wl = 0, pl = 0;
    const char *set = attr_of(t, "srcset", &sl);
    const char *wv = attr_of(t, "width", &wl);
    int w = 0;
    if (wv != NULL && wl < 12) {
        char num[12];
        memcpy(num, wv, wl);
        num[wl] = '\0';
        w = atoi(num);
    }
    const char *pick = w > 0 ? pick_srcset(set, sl, w, &pl) : NULL;
    const char *cur = first_attr(t);
    put(b, t->start, (size_t)(cur - t->start));
    attr a;
    while (next_attr(t, &cur, &a)) {
        if (a.nlen == 6 && strncasecmp(a.name, "srcset", 6) == 0)
            continue;
        put(b, " ", 1);
        if (a.nlen == 3 && strncasecmp(a.name, "src", 3) == 0 && pick != NULL) {
            put(b, "src=\"", 5);
            if (pick[0] == '/' && pl > 1 && pick[1] == '/')
                put(b, "https:", 6);
            put(b, pick, pl);
            put(b, "\"", 1);
            continue;
        }
        const char *aend = cur;   // after the closing quote
        // Protocol-relative src: https.
        if (a.nlen == 3 && strncasecmp(a.name, "src", 3) == 0 && a.vlen > 1 && a.val[0] == '/' && a.val[1] == '/') {
            put(b, a.name, (size_t)(a.val - a.name));
            put(b, "https:", 6);
            put(b, a.val, (size_t)(aend - a.val));
        } else {
            put(b, a.name, (size_t)(aend - a.name));
        }
    }
    put(b, cur, (size_t)(t->end - cur));
}

// A math element: its fallback image's alt text stands for it. false: no image to take it from.
static bool put_math(buf *b, const tag *t, const char *end, const char **after)
{
    const char *e = find_end(t, end);
    if (e == NULL)
        return false;
    tag u;
    const char *s = t->end;
    while (find_tag(s, e, &u)) {
        s = u.end;
        if (!u.closing && strcmp(u.name, "img") == 0) {
            size_t vl;
            const char *alt = attr_of(&u, "alt", &vl);
            if (alt == NULL)
                return false;
            put(b, alt, vl);
            *after = e;
            return true;
        }
    }
    return false;
}

char *wiki_clean(const char *html, size_t len, const char *lang, size_t *out_len)
{
    buf b = { malloc(len + 64), 0, len + 64, false };
    if (b.p == NULL)
        return NULL;
    b.p[0] = '\0';
    const char *s = html, *end = html + len;
    while (s < end) {
        const char *lt = memchr(s, '<', (size_t)(end - s));
        if (lt == NULL) {
            put(&b, s, (size_t)(end - s));
            break;
        }
        put(&b, s, (size_t)(lt - s));
        s = lt;
        if (end - lt >= 4 && strncmp(lt, "<!--", 4) == 0) {   // comments pass through
            const char *c = strstr(lt + 4, "-->");
            const char *e = c != NULL && c < end ? c + 3 : end;
            put(&b, lt, (size_t)(e - lt));
            s = e;
            continue;
        }
        tag t;
        if (!read_tag(lt, end, &t)) {   // a stray '<' (or a tag that never ends): keep
            put(&b, lt, 1);
            s = lt + 1;
            continue;
        }
        s = t.end;
        if (t.closing) {
            put(&b, t.start, (size_t)(t.end - t.start));
            continue;
        }
        const char *after;
        if (strcmp(t.name, "span") == 0 && tag_has_class(&t, "mwe-math-element") && !t.selfclose
            && put_math(&b, &t, end, &after)) {
            s = after;
            continue;
        }
        if (is_h2(&t) && !t.selfclose) {
            const char *he = find_end(&t, end);
            if (he != NULL) {
                char text[96];
                plain(t.end, he, text, sizeof text);
                if (section_dropped(text, lang)) {
                    s = section_end(he, end);
                    continue;
                }
            }
        }
        if (drop_element(&t)) {
            if (t.selfclose || is_void(t.name)) {
                continue;
            }
            if (strcmp(t.name, "style") == 0 || strcmp(t.name, "script") == 0) {
                char close[24];
                snprintf(close, sizeof close, "</%s", t.name);
                const char *c = NULL;
                for (const char *p = t.end; p < end && c == NULL; p++)
                    if (*p == '<' && strncasecmp(p, close, strlen(close)) == 0)
                        c = p;
                const char *gt = c != NULL ? memchr(c, '>', (size_t)(end - c)) : NULL;
                if (gt != NULL) {
                    s = gt + 1;
                    continue;
                }
            } else {
                const char *e = find_end(&t, end);
                if (e != NULL) {
                    s = e;
                    continue;
                }
            }
            // The end was not found: keep the element.
        }
        size_t sl;
        if (strcmp(t.name, "img") == 0 && attr_of(&t, "srcset", &sl) != NULL)
            put_img(&b, &t);
        else
            put_tag(&b, &t);
    }
    if (b.bad) {
        free(b.p);
        return NULL;
    }
    if (out_len != NULL)
        *out_len = b.n;
    return b.p;
}
