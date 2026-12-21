// rss: feed parser on yxml. See rss.h and doc/developer/lib-rss.md.
//
// yxml gives one token at a time and resolves no namespaces, so the parser keeps a stack of
// levels (what each open element means: item, channel, a text field, ...) and maps by that
// path, not by the bare name: an item's <title> and the channel's <title> are different
// fields. Text goes into string builders; an item's builders are copied into one arena when
// the item closes, so a finished document owns a single block of strings.
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "rss.h"
#include "rss_internal.h"
#include "yxml.h"

#define MAXD 48         // open elements followed; deeper ones end the parse
#define YSTACK 512      // yxml's stack: element and attribute names
#define HEAD_MAX 256    // bytes held back to read the prolog's encoding

// The string builders. Item ones first: they are cleared at each item's start.
enum {
    B_TITLE, B_LINK, B_AUTHOR, B_DATE, B_PUB, B_UPD, B_GUID, B_DESC, B_CONTENT,
    B_IMG_THUMB, B_IMG_CONTENT, B_IMG_ENCL,
    B_FTITLE, B_FLINK, B_FDESC,                         // the feed's own
    B_A_HREF, B_A_REL, B_A_URL, B_A_TYPE, B_A_MEDIUM,   // attributes of the element being started
    NB
};
#define B_ITEM_LAST B_IMG_ENCL

enum { C_NONE, C_ROOT, C_CHANNEL, C_ITEM, C_AUTHOR, C_NESTED };         // what an open element is
enum { K_NONE, K_ALINK, K_ENCL, K_THUMB, K_MCONTENT };                  // elements read by their attributes
enum { M_PLAIN, M_HTML, M_XHTML, M_TEXTESC };                           // how a captured field's content is stored
enum { CS_UTF8, CS_LATIN1, CS_CP1252, CS_OTHER };

typedef struct {
    char *p;
    size_t len, cap, max;
    bool trunc;
} sb;

struct lvl {
    uint8_t ctx, kind;
    int8_t b;           // builder of a text field, -1 when none
    bool wb;            // written back as markup into the capture
    bool silent;        // ... except the xhtml wrapper div
    bool is_void;
    char name[24];      // a nested element's name for its end tag (yxml's elem is the parent's by then)
};

struct rss_parser {
    yxml_t x;
    unsigned char ystack[YSTACK];
    sb b[NB];

    char *arena;
    size_t alen, acap;
    rss_item *items;
    int nitems, icap;
    bool dropped;

    bool oom, dead;
    char error[96];

    unsigned char head[HEAD_MAX];
    size_t nhead;
    bool head_done;
    int cs;
    char charset[32];
    bool charset_known;

    bool root_ok, not_feed;
    rss_format fmt;
    char root_name[32];
    struct lvl lv[MAXD];
    int d;
    bool tag_open;
    int cur_attr;           // builder an attribute value goes to, -1 when not wanted
    bool wb_attr;           // the attribute belongs to an element written back

    bool cap;               // inside a text field
    int cap_depth, cap_b, cap_mode;
    bool cap_br, title_strip;
};

// ---- builders and the arena ----

static bool sb_add(rss_parser *p, sb *s, const char *d, size_t n)
{
    size_t room = s->max - s->len;
    if (n > room) {
        n = room;
        s->trunc = true;
    }
    if (n == 0)
        return true;
    if (s->len + n + 1 > s->cap) {
        size_t nc = s->cap ? s->cap : 64;
        while (nc < s->len + n + 1)
            nc *= 2;
        char *np = realloc(s->p, nc);
        if (!np) {
            p->oom = true;
            return false;
        }
        s->p = np;
        s->cap = nc;
    }
    memcpy(s->p + s->len, d, n);
    s->len += n;
    s->p[s->len] = 0;
    return true;
}

static void sb_str(rss_parser *p, sb *s, const char *str) { sb_add(p, s, str, strlen(str)); }

static void sb_clear(sb *s)
{
    s->len = 0;
    s->trunc = false;
    if (s->p)
        s->p[0] = 0;
}

// Append text as HTML source: & < > (and the quote inside an attribute value) escaped.
static void sb_escaped(rss_parser *p, sb *s, const char *d, size_t n, bool quote)
{
    for (size_t i = 0; i < n; i++) {
        switch (d[i]) {
        case '&': sb_str(p, s, "&amp;"); break;
        case '<': sb_str(p, s, "&lt;"); break;
        case '>': sb_str(p, s, "&gt;"); break;
        case '"':
            if (quote)
                sb_str(p, s, "&quot;");
            else
                sb_add(p, s, d + i, 1);
            break;
        default: sb_add(p, s, d + i, 1);
        }
    }
}

// Bytes in the arena start with a NUL at offset 0: the empty string.
static size_t arena_put(rss_parser *p, const char *s, size_t n)
{
    if (n == 0)
        return 0;
    if (p->alen + n + 1 > p->acap) {
        size_t nc = p->acap * 2;
        while (nc < p->alen + n + 1)
            nc *= 2;
        char *na = realloc(p->arena, nc);
        if (!na) {
            p->oom = true;
            return 0;
        }
        p->arena = na;
        p->acap = nc;
    }
    size_t off = p->alen;
    memcpy(p->arena + off, s, n);
    p->arena[off + n] = 0;
    p->alen += n + 1;
    return off;
}

// Copy a builder into the arena; the offset (0 = ""). A cut string loses a character the
// cap split in the middle; plain strings lose their edge blanks.
static size_t put(rss_parser *p, const sb *s, bool html)
{
    if (s->len == 0)
        return 0;
    const char *t = s->p;
    size_t n = s->len;
    if (s->trunc) {
        size_t j = n - 1;
        while (j > 0 && ((unsigned char)t[j] & 0xC0) == 0x80 && n - j < 4)
            j--;
        unsigned char lead = (unsigned char)t[j];
        size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if ((lead & 0x80) && n - j < need)
            n = j;
    }
    if (!html) {
        while (n && isspace((unsigned char)t[n - 1]))
            n--;
        while (n && isspace((unsigned char)*t)) {
            t++;
            n--;
        }
    }
    return arena_put(p, t, n);
}

// ---- charsets ----

// U+0080..U+009F of Windows-1252 (a copy of sdk/mail/mime.c's table: this library must
// not link the mail one).
static const uint16_t cp1252[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

static int charset_id(const char *name, bool *known)
{
    static const struct { const char *name; int id; bool known; } tab[] = {
        {"utf-8", CS_UTF8, true}, {"utf8", CS_UTF8, true}, {"us-ascii", CS_UTF8, true}, {"ascii", CS_UTF8, true},
        {"iso-8859-1", CS_LATIN1, true}, {"iso8859-1", CS_LATIN1, true}, {"iso_8859-1", CS_LATIN1, true},
        {"latin1", CS_LATIN1, true}, {"latin-1", CS_LATIN1, true}, {"l1", CS_LATIN1, true},
        {"windows-1252", CS_CP1252, true}, {"cp1252", CS_CP1252, true}, {"win-1252", CS_CP1252, true},
    };
    for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (strcasecmp(name, tab[i].name) == 0) {
            *known = tab[i].known;
            return tab[i].id;
        }
    *known = false;
    return CS_OTHER;
}

// ---- tokens ----

static void fail(rss_parser *p, const char *what)
{
    if (!p->dead && !p->not_feed)
        snprintf(p->error, sizeof p->error, "line %u: %s", (unsigned)p->x.line, what);
    p->dead = true;
}

static const char *local(const rss_parser *p, const char *name)
{
    return p->fmt == RSS_FMT_ATOM && strncmp(name, "atom:", 5) == 0 ? name + 5 : name;
}

static bool starts_i(const char *s, const char *prefix) { return strncasecmp(s, prefix, strlen(prefix)) == 0; }

static bool is_void(const char *name)
{
    static const char *const v[] = {"br", "hr", "img", "input", "meta", "link", "wbr", "col", "area", "base", "embed", "source", "track", "param"};
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++)
        if (strcasecmp(name, v[i]) == 0)
            return true;
    return false;
}

static bool image_url(const char *u)
{
    size_t n = strcspn(u, "?#");
    static const char *const ext[] = {".jpg", ".jpeg", ".png", ".gif", ".webp"};
    for (size_t i = 0; i < sizeof ext / sizeof ext[0]; i++) {
        size_t l = strlen(ext[i]);
        if (n >= l && strncasecmp(u + n - l, ext[i], l) == 0)
            return true;
    }
    return false;
}

// What an element means, from its parent's meaning and its name.
static struct lvl classify(rss_parser *p, const struct lvl *parent, const char *rawname)
{
    struct lvl l = {.ctx = C_NONE, .kind = K_NONE, .b = -1};
    const char *n = local(p, rawname);
    bool atom = p->fmt == RSS_FMT_ATOM;
    switch (parent->ctx) {
    case C_ROOT:
        if (!atom && strcmp(n, "channel") == 0)
            l.ctx = C_CHANNEL;
        else if (p->fmt == RSS_FMT_RDF && strcmp(n, "item") == 0)
            l.ctx = C_ITEM;
        break;
    case C_CHANNEL:
        if (strcmp(n, "title") == 0)
            l.b = B_FTITLE;
        else if (strcmp(n, "link") == 0) {
            if (atom)
                l.kind = K_ALINK;
            else
                l.b = B_FLINK;
        } else if (strcmp(n, atom ? "subtitle" : "description") == 0)
            l.b = B_FDESC;
        else if (strcmp(n, atom ? "entry" : "item") == 0)
            l.ctx = C_ITEM;
        break;
    case C_ITEM:
        if (strcmp(n, "title") == 0)
            l.b = B_TITLE;
        else if (strcmp(n, "link") == 0) {
            if (atom)
                l.kind = K_ALINK;
            else
                l.b = B_LINK;
        } else if (strcmp(n, atom ? "summary" : "description") == 0)
            l.b = B_DESC;
        else if (strcmp(n, atom ? "content" : "content:encoded") == 0)
            l.b = B_CONTENT;
        else if (strcmp(n, atom ? "id" : "guid") == 0)
            l.b = B_GUID;
        else if (atom && strcmp(n, "published") == 0)
            l.b = B_PUB;
        else if (atom && strcmp(n, "updated") == 0)
            l.b = B_UPD;
        else if (!atom && (strcmp(n, "pubDate") == 0 || strcmp(n, "dc:date") == 0))
            l.b = B_DATE;
        else if (atom && strcmp(n, "author") == 0)
            l.ctx = C_AUTHOR;
        else if (!atom && (strcmp(n, "author") == 0 || strcmp(n, "dc:creator") == 0)) {
            l.b = B_AUTHOR;
        } else if (strcmp(n, "enclosure") == 0)
            l.kind = K_ENCL;
        else if (strcmp(n, "media:thumbnail") == 0)
            l.kind = K_THUMB;
        else if (strcmp(n, "media:content") == 0)
            l.kind = K_MCONTENT;
        break;
    case C_AUTHOR:
        if (strcmp(n, "name") == 0)
            l.b = B_AUTHOR;
        break;
    default:
        break;      // inside an element we ignore: everything below is ignored too
    }
    // First wins: a repeated field (a second <link>, say) is usually a mirror.
    if (l.b >= 0 && p->b[l.b].len > 0)
        l.b = -1;
    return l;
}

// Store a URL attribute in an image slot unless it already holds one.
static void image_slot(rss_parser *p, int slot, const sb *url)
{
    if (url->len > 0 && p->b[slot].len == 0)
        sb_add(p, &p->b[slot], url->p, url->len);
}

// The start tag is complete (the first token after the element's name and attributes):
// read the attributes that matter and decide how its content is stored.
static void start_done(rss_parser *p, bool empty)
{
    p->tag_open = false;
    struct lvl *l = &p->lv[p->d - 1];
    const struct lvl *parent = p->d > 1 ? &p->lv[p->d - 2] : NULL;
    sb *a = p->b;

    if (l->ctx == C_NESTED) {
        if (l->wb && !l->silent) {
            if (empty) {
                if (l->is_void)
                    sb_str(p, &p->b[p->cap_b], "/>");
                else {
                    sb_str(p, &p->b[p->cap_b], "></");
                    sb_str(p, &p->b[p->cap_b], l->name);
                    sb_str(p, &p->b[p->cap_b], ">");
                }
                l->wb = false;      // its end tag is done
            } else
                sb_str(p, &p->b[p->cap_b], ">");
        }
        return;
    }

    if (l->kind != K_NONE && parent) {
        bool in_item = parent->ctx == C_ITEM;
        switch (l->kind) {
        case K_ALINK: {
            const char *rel = a[B_A_REL].len ? a[B_A_REL].p : "alternate";
            if (strcmp(rel, "alternate") == 0) {
                int dst = in_item ? B_LINK : B_FLINK;
                if (p->b[dst].len == 0)
                    sb_add(p, &p->b[dst], a[B_A_HREF].p, a[B_A_HREF].len);
            } else if (in_item && strcmp(rel, "enclosure") == 0 && starts_i(a[B_A_TYPE].len ? a[B_A_TYPE].p : "", "image/"))
                image_slot(p, B_IMG_ENCL, &a[B_A_HREF]);
            break;
        }
        case K_ENCL:
            if (in_item && starts_i(a[B_A_TYPE].len ? a[B_A_TYPE].p : "", "image/"))
                image_slot(p, B_IMG_ENCL, &a[B_A_URL]);
            break;
        case K_THUMB:
            if (in_item)
                image_slot(p, B_IMG_THUMB, &a[B_A_URL]);
            break;
        case K_MCONTENT: {
            const char *type = a[B_A_TYPE].len ? a[B_A_TYPE].p : "";
            const char *medium = a[B_A_MEDIUM].len ? a[B_A_MEDIUM].p : "";
            bool img = strcmp(medium, "image") == 0 || starts_i(type, "image/") ||
                       (!*medium && !*type && a[B_A_URL].len && image_url(a[B_A_URL].p));
            if (in_item && img)
                image_slot(p, B_IMG_CONTENT, &a[B_A_URL]);
            break;
        }
        }
    }

    if (l->b >= 0) {
        bool html = l->b == B_DESC || l->b == B_CONTENT;
        const char *type = a[B_A_TYPE].len ? a[B_A_TYPE].p : "text";
        p->cap = true;
        p->cap_depth = p->d - 1;
        p->cap_b = l->b;
        p->cap_mode = M_PLAIN;
        p->cap_br = false;
        if (html) {
            if (p->fmt != RSS_FMT_ATOM)
                p->cap_mode = M_HTML;
            else if (strcasecmp(type, "html") == 0 || strcasecmp(type, "text/html") == 0)
                p->cap_mode = M_HTML;
            else if (strcasecmp(type, "xhtml") == 0 || strstr(type, "xml"))
                p->cap_mode = M_XHTML;
            else {
                p->cap_mode = M_TEXTESC;
                p->cap_br = l->b == B_CONTENT;
            }
        } else if (l->b == B_TITLE && p->fmt == RSS_FMT_ATOM && strcasecmp(type, "html") == 0)
            p->title_strip = true;       // an escaped-HTML title: tags removed when the item closes
    }
}

static void item_reset(rss_parser *p)
{
    for (int i = 0; i <= B_ITEM_LAST; i++)
        sb_clear(&p->b[i]);
    p->title_strip = false;
}

// Plain-text version of HTML source: tags removed, the usual entities decoded.
static void strip_html(char *s)
{
    char *o = s;
    bool in_tag = false;
    for (const char *i = s; *i; i++) {
        if (in_tag) {
            if (*i == '>')
                in_tag = false;
        } else if (*i == '<')
            in_tag = true;
        else if (*i == '&') {
            static const struct { const char *e; char c; } ent[] = {
                {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&apos;", '\''}, {"&nbsp;", ' '},
            };
            size_t k;
            for (k = 0; k < sizeof ent / sizeof ent[0]; k++) {
                size_t l = strlen(ent[k].e);
                if (strncmp(i, ent[k].e, l) == 0) {
                    *o++ = ent[k].c;
                    i += l - 1;
                    break;
                }
            }
            if (k == sizeof ent / sizeof ent[0])
                *o++ = *i;
        } else
            *o++ = *i;
    }
    *o = 0;
}

static void item_end(rss_parser *p)
{
    if (p->nitems >= RSS_MAX_ITEMS) {
        p->dropped = true;
        return;
    }
    if (p->nitems == p->icap) {
        int nc = p->icap ? p->icap * 2 : 16;
        rss_item *ni = realloc(p->items, (size_t)nc * sizeof *ni);
        if (!ni) {
            p->oom = true;
            return;
        }
        p->items = ni;
        p->icap = nc;
    }
    rss_item *it = &p->items[p->nitems];
    memset(it, 0, sizeof *it);
    sb *b = p->b;

    if (p->title_strip && b[B_TITLE].len) {
        strip_html(b[B_TITLE].p);
        b[B_TITLE].len = strlen(b[B_TITLE].p);
    }
    // Strings hold arena offsets until rss_end turns them into pointers.
#define OFF(x) ((const char *)(uintptr_t)(x))
    it->title = OFF(put(p, &b[B_TITLE], false));
    it->link = OFF(put(p, &b[B_LINK], false));
    it->author = OFF(put(p, &b[B_AUTHOR], false));
    const sb *date = b[B_PUB].len ? &b[B_PUB] : b[B_UPD].len ? &b[B_UPD] : &b[B_DATE];
    it->date_raw = OFF(put(p, date, false));
    if (date->len) {
        // date_raw was trimmed; parse the trimmed copy.
        const char *raw = p->arena + (uintptr_t)it->date_raw;
        time_t t;
        if (rss__date(raw, &t) == 0)
            it->date = t;
    }
    const sb *body = b[B_CONTENT].len ? &b[B_CONTENT] : &b[B_DESC];
    it->html = OFF(put(p, body, true));
    const sb *img = b[B_IMG_THUMB].len ? &b[B_IMG_THUMB] : b[B_IMG_CONTENT].len ? &b[B_IMG_CONTENT] : &b[B_IMG_ENCL];
    it->image = OFF(put(p, img, false));
    const sb *key = b[B_GUID].len ? &b[B_GUID] : b[B_LINK].len ? &b[B_LINK] : &b[B_TITLE];
    it->key = OFF(put(p, key, false));
    it->truncated = body->trunc;
    for (int i = 0; i <= B_ITEM_LAST; i++)
        if (i != B_DESC && i != B_CONTENT && b[i].trunc)
            it->truncated = true;
#undef OFF
    p->nitems++;
}

static void do_elemstart(rss_parser *p)
{
    const char *name = p->x.elem;
    if (p->d >= MAXD) {
        fail(p, "elements nested too deeply");
        return;
    }
    for (int i = B_A_HREF; i < NB; i++)
        sb_clear(&p->b[i]);
    p->cur_attr = -1;
    p->wb_attr = false;

    struct lvl l = {.ctx = C_NONE, .kind = K_NONE, .b = -1};
    if (p->d == 0) {
        if (strcmp(name, "rss") == 0)
            p->fmt = RSS_FMT_RSS;
        else if (strcmp(name, "rdf:RDF") == 0)
            p->fmt = RSS_FMT_RDF;
        else if (strcmp(name, "feed") == 0 || strcmp(name, "atom:feed") == 0)
            p->fmt = RSS_FMT_ATOM;
        else {
            snprintf(p->root_name, sizeof p->root_name, "%s", name);
            p->not_feed = true;
            return;
        }
        p->root_ok = true;
        l.ctx = p->fmt == RSS_FMT_ATOM ? C_CHANNEL : C_ROOT;
    } else if (p->cap) {
        l.ctx = C_NESTED;
        int nest = p->d - p->cap_depth;     // 1 for a child of the field
        if (p->cap_mode == M_HTML || p->cap_mode == M_XHTML) {
            l.wb = true;
            l.is_void = is_void(name);
            snprintf(l.name, sizeof l.name, "%s", name);
            if (p->cap_mode == M_XHTML && nest == 1 && (strcmp(name, "div") == 0 || strcmp(name, "xhtml:div") == 0))
                l.silent = true;        // the wrapper div is not part of the content
            if (!l.silent) {
                sb_str(p, &p->b[p->cap_b], "<");
                sb_str(p, &p->b[p->cap_b], name);
                p->wb_attr = true;
            }
        }
    } else {
        l = classify(p, &p->lv[p->d - 1], name);
        if (l.ctx == C_ITEM)
            item_reset(p);
    }
    p->lv[p->d++] = l;
    p->tag_open = true;
}

static void do_elemend(rss_parser *p)
{
    if (p->d == 0)
        return;
    struct lvl *l = &p->lv[p->d - 1];
    if (l->ctx == C_NESTED) {
        if (l->wb && !l->silent && !l->is_void) {
            sb_str(p, &p->b[p->cap_b], "</");
            sb_str(p, &p->b[p->cap_b], l->name);
            sb_str(p, &p->b[p->cap_b], ">");
        }
    } else {
        if (p->cap && p->cap_depth == p->d - 1)
            p->cap = false;
        if (l->ctx == C_ITEM)
            item_end(p);
    }
    p->d--;
}

static void do_content(rss_parser *p)
{
    if (!p->cap)
        return;
    sb *s = &p->b[p->cap_b];
    const char *d = p->x.data;
    size_t n = strlen(d);
    bool nested = p->d - 1 > p->cap_depth;
    switch (p->cap_mode) {
    case M_PLAIN:
        for (size_t i = 0; i < n; i++) {
            char c = d[i];
            if (c == '\n' || c == '\r' || c == '\t')
                c = ' ';
            if (c == ' ' && (s->len == 0 || s->p[s->len - 1] == ' '))
                continue;       // collapse blanks, none at the start
            sb_add(p, s, &c, 1);
        }
        break;
    case M_HTML:
        if (nested)
            sb_escaped(p, s, d, n, false);
        else
            sb_add(p, s, d, n);     // the text is HTML source already
        break;
    case M_XHTML:
        sb_escaped(p, s, d, n, false);
        break;
    default:    // M_TEXTESC
        for (size_t i = 0; i < n; i++) {
            if (d[i] == '\n' && p->cap_br)
                sb_str(p, s, "<br>");
            else if (d[i] == '\r' && p->cap_br)
                continue;
            else
                sb_escaped(p, s, d + i, 1, false);
        }
        break;
    }
}

static void do_attrstart(rss_parser *p)
{
    static const struct { const char *name; int b; } want[] = {
        {"href", B_A_HREF}, {"rel", B_A_REL}, {"url", B_A_URL}, {"type", B_A_TYPE}, {"medium", B_A_MEDIUM},
    };
    p->cur_attr = -1;
    const char *a = p->x.attr;
    if (p->d > 0 && p->lv[p->d - 1].ctx != C_NESTED)
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
            if (strcmp(a, want[i].name) == 0)
                p->cur_attr = want[i].b;
    if (p->wb_attr) {
        sb *s = &p->b[p->cap_b];
        sb_str(p, s, " ");
        sb_str(p, s, a);
        sb_str(p, s, "=\"");
    }
}

static void token(rss_parser *p, yxml_ret_t r)
{
    switch (r) {
    case YXML_ATTRSTART:
        do_attrstart(p);
        return;
    case YXML_ATTRVAL:
        if (p->cur_attr >= 0)
            sb_str(p, &p->b[p->cur_attr], p->x.data);
        if (p->wb_attr)
            sb_escaped(p, &p->b[p->cap_b], p->x.data, strlen(p->x.data), true);
        return;
    case YXML_ATTREND:
        p->cur_attr = -1;
        if (p->wb_attr)
            sb_str(p, &p->b[p->cap_b], "\"");
        return;
    case YXML_ELEMSTART:
        if (p->tag_open)
            start_done(p, false);
        p->wb_attr = false;
        do_elemstart(p);
        return;
    case YXML_ELEMEND:
        if (p->tag_open)
            start_done(p, true);
        p->wb_attr = false;
        do_elemend(p);
        return;
    case YXML_CONTENT:
        if (p->tag_open)
            start_done(p, false);
        do_content(p);
        return;
    case YXML_ESYN: fail(p, "syntax error"); return;
    case YXML_ECLOSE: fail(p, "end tag does not match its start tag"); return;
    case YXML_ESTACK: fail(p, "elements nested too deeply or names too long"); return;
    case YXML_EREF: fail(p, "unknown entity or bad character reference"); return;
    case YXML_EEOF: fail(p, "unexpected end of file"); return;
    default:
        if (p->tag_open)
            start_done(p, false);
        return;
    }
}

static void ybyte(rss_parser *p, unsigned char c)
{
    if (p->dead || p->not_feed || p->oom)
        return;
    yxml_ret_t r = yxml_parse(&p->x, c);
    if (r != YXML_OK)
        token(p, r);
}

static void conv(rss_parser *p, unsigned char c)
{
    if (c < 0x80 || p->cs == CS_UTF8 || p->cs == CS_OTHER) {
        ybyte(p, c);
        return;
    }
    unsigned cp = c;
    if (p->cs == CS_CP1252 && c < 0xA0)
        cp = cp1252[c - 0x80];
    if (cp < 0x800) {
        ybyte(p, (unsigned char)(0xC0 | cp >> 6));
        ybyte(p, (unsigned char)(0x80 | (cp & 0x3F)));
    } else {
        ybyte(p, (unsigned char)(0xE0 | cp >> 12));
        ybyte(p, (unsigned char)(0x80 | ((cp >> 6) & 0x3F)));
        ybyte(p, (unsigned char)(0x80 | (cp & 0x3F)));
    }
}

// The prolog's encoding, once enough bytes are in: then everything held back goes on.
static void head_flush(rss_parser *p)
{
    if (p->head_done)
        return;
    p->head_done = true;
    const unsigned char *s = p->head;
    size_t n = p->nhead, skip = 0;
    if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF)
        skip = 3;
    if (n - skip >= 5 && memcmp(s + skip, "<?xml", 5) == 0) {
        const char *end = memchr(s + skip, '>', n - skip);
        size_t len = end ? (size_t)((const unsigned char *)end - s) - skip : n - skip;
        for (size_t i = skip; i + 8 < skip + len; i++) {
            if (strncasecmp((const char *)s + i, "encoding", 8) != 0)
                continue;
            size_t j = i + 8;
            while (j < skip + len && (s[j] == ' ' || s[j] == '='))
                j++;
            if (j < skip + len && (s[j] == '"' || s[j] == '\'')) {
                unsigned char q = s[j++];
                size_t k = 0;
                while (j < skip + len && s[j] != q && k < sizeof p->charset - 1)
                    p->charset[k++] = (char)s[j++];
                p->charset[k] = 0;
                p->cs = charset_id(p->charset, &p->charset_known);
            }
            break;
        }
    }
    for (size_t i = skip; i < n; i++)
        conv(p, s[i]);
}

// ---- public ----

rss_parser *rss_new(void)
{
    rss_parser *p = calloc(1, sizeof *p);
    if (!p)
        return NULL;
    p->acap = 1024;
    p->arena = calloc(1, p->acap);       // offset 0: ""
    if (!p->arena) {
        free(p);
        return NULL;
    }
    p->alen = 1;
    for (int i = 0; i < NB; i++)
        p->b[i].max = (i == B_DESC || i == B_CONTENT) ? RSS_MAX_TEXT : RSS_MAX_FIELD;
    yxml_init(&p->x, p->ystack, sizeof p->ystack);
    strcpy(p->charset, "UTF-8");
    p->charset_known = true;
    p->cur_attr = -1;
    return p;
}

int rss_feed(rss_parser *p, const void *buf, size_t n)
{
    const unsigned char *s = buf;
    for (size_t i = 0; i < n; i++) {
        if (!p->head_done) {
            p->head[p->nhead++] = s[i];
            size_t skip = (p->nhead >= 3 && p->head[0] == 0xEF && p->head[1] == 0xBB && p->head[2] == 0xBF) ? 3 : 0;
            if (p->nhead - skip >= 5) {
                if (memcmp(p->head + skip, "<?xml", 5) != 0 || p->nhead == HEAD_MAX || s[i] == '>')
                    head_flush(p);
            }
        } else
            conv(p, s[i]);
        if (p->oom) {
            errno = ENOMEM;
            return -1;
        }
    }
    return 0;
}

static const char *or_empty(const rss_parser *p, size_t off) { return p->arena + off; }

struct doc_priv {
    rss_doc pub;        // first: rss_free casts back
    char *arena;
};

rss_doc *rss_end(rss_parser *p, char *err, size_t err_size)
{
    rss_doc *result = NULL;
    int e = 0;
    char msg[128] = "";
    struct doc_priv *dp = NULL;

    if (err && err_size)
        err[0] = 0;
    head_flush(p);
    if (p->oom) {
        e = ENOMEM;
        snprintf(msg, sizeof msg, "out of memory");
        goto out;
    }
    if (p->not_feed) {
        e = EBADMSG;
        snprintf(msg, sizeof msg, "not a feed (root <%s>)", p->root_name);
        goto out;
    }
    if (!p->root_ok) {
        e = EBADMSG;
        if (p->dead)
            snprintf(msg, sizeof msg, "not a feed (%s)", p->error);
        else
            snprintf(msg, sizeof msg, "not a feed (%s)", p->x.total ? "no root element" : "empty");
        goto out;
    }
    if (!p->dead && yxml_eof(&p->x) != YXML_OK)
        fail(p, "unexpected end of file");

    dp = calloc(1, sizeof *dp);
    if (!dp) {
        e = ENOMEM;
        snprintf(msg, sizeof msg, "out of memory");
        goto out;
    }
    rss_doc *d = &dp->pub;
    d->format = p->fmt;
    size_t t = put(p, &p->b[B_FTITLE], false), l = put(p, &p->b[B_FLINK], false), ds = put(p, &p->b[B_FDESC], false);
    size_t cs = arena_put(p, p->charset, strlen(p->charset)), er = arena_put(p, p->error, strlen(p->error));
    if (p->oom) {
        free(dp);
        dp = NULL;
        e = ENOMEM;
        snprintf(msg, sizeof msg, "out of memory");
        goto out;
    }
    // Offsets become pointers now that the arena stops moving.
    for (int i = 0; i < p->nitems; i++) {
        rss_item *it = &p->items[i];
        const char **f[] = {&it->key, &it->title, &it->link, &it->author, &it->date_raw, &it->html, &it->image};
        for (size_t k = 0; k < sizeof f / sizeof f[0]; k++)
            *f[k] = or_empty(p, (uintptr_t)*f[k]);
    }
    d->title = or_empty(p, t);
    d->link = or_empty(p, l);
    d->description = or_empty(p, ds);
    d->charset = or_empty(p, cs);
    d->charset_known = p->charset_known;
    d->error = or_empty(p, er);
    d->items_dropped = p->dropped;
    d->nitems = p->nitems;
    d->items = p->items;
    dp->arena = p->arena;
    p->items = NULL;
    p->arena = NULL;
    result = d;

out:
    if (e && err && err_size)
        snprintf(err, err_size, "%s", msg);
    for (int i = 0; i < NB; i++)
        free(p->b[i].p);
    free(p->items);
    free(p->arena);
    free(p);
    errno = e;
    return result;
}

void rss_free(rss_doc *d)
{
    if (!d)
        return;
    struct doc_priv *dp = (struct doc_priv *)d;
    free(d->items);
    free(dp->arena);
    free(dp);
}
