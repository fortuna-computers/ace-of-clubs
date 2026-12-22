// body: see body.h.
#include "body.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mime.h"

static bool is_attachment(const mime_part_t *p)
{
    return strcmp(p->disposition, "attachment") == 0;
}

static const mime_part_t *pick(const mime_part_t *p, const char *type, const char *subtype)
{
    if (p->nkids == 0)
        return strcmp(p->type, type) == 0 && strcmp(p->subtype, subtype) == 0 && !is_attachment(p) ? p : NULL;
    for (size_t i = 0; i < p->nkids; i++) {
        const mime_part_t *r = pick(&p->kids[i], type, subtype);
        if (r != NULL)
            return r;
    }
    return NULL;
}

void body_pick(const mime_part_t *root, const mime_part_t **plain, const mime_part_t **html)
{
    *plain = *html = NULL;
    if (root == NULL)
        return;
    *plain = pick(root, "text", "plain");
    *html = pick(root, "text", "html");
}

uint8_t *body_transfer_decode(const mime_part_t *p, const char *raw, size_t len, size_t *n)
{
    uint8_t *bin = malloc(len + 5);
    if (bin == NULL)
        return NULL;
    if (strcmp(p->encoding, "base64") == 0) {
        long r = mime_b64_decode(raw, len, bin, len + 4);
        if (r < 0) {
            free(bin);
            errno = EILSEQ;
            return NULL;
        }
        *n = (size_t)r;
    } else if (strcmp(p->encoding, "quoted-printable") == 0) {
        size_t used;
        *n = mime_qp_decode(raw, len, bin, len + 4, &used);
    } else {
        memcpy(bin, raw, len);
        *n = len;
    }
    bin[*n] = '\0';
    return bin;
}

char *body_decode(const mime_part_t *p, const char *raw, size_t len)
{
    size_t n;
    uint8_t *bin = body_transfer_decode(p, raw, len, &n);
    if (bin == NULL)
        return NULL;
    size_t cap = n * 3 + 4;
    char *text = malloc(cap);
    if (text == NULL) {
        free(bin);
        return NULL;
    }
    const char *cs = p->charset[0] != '\0' ? p->charset : "utf-8";
    long r = mime_to_utf8(cs, (const char *)bin, n, text, cap);
    if (r < 0)
        r = mime_to_utf8("iso-8859-1", (const char *)bin, n, text, cap);
    free(bin);
    if (r < 0) {
        free(text);
        errno = EILSEQ;
        return NULL;
    }
    return text;
}

char *body_text(const mime_part_t *p, const char *raw, size_t len)
{
    char *text = body_decode(p, raw, len);
    if (text == NULL || strcmp(p->subtype, "html") != 0)
        return text;
    size_t n = strlen(text);
    char *plain = malloc(n + 1);
    if (plain == NULL) {
        free(text);
        errno = ENOMEM;
        return NULL;
    }
    mime_strip_html(text, n, plain, n + 1);
    free(text);
    return plain;
}

// The parts that are not the text shown: files, images, anything with a name.
size_t body_attachments(const mime_part_t *x, const mime_part_t *shown, body_att_t *out, size_t max)
{
    if (x == NULL || max == 0)
        return 0;
    if (x->nkids > 0) {
        size_t n = 0;
        for (size_t i = 0; i < x->nkids && n < max; i++)
            n += body_attachments(&x->kids[i], shown, out + n, max - n);
        return n;
    }
    if (x == shown)
        return 0;
    if (x->filename[0] == '\0' && strcmp(x->disposition, "attachment") != 0 && strcmp(x->type, "text") == 0)
        return 0;
    body_att_t *a = out;
    snprintf(a->type, sizeof a->type, "%s/%s", x->type, x->subtype);
    snprintf(a->name, sizeof a->name, "%s", x->filename[0] != '\0' ? x->filename : a->type);
    snprintf(a->section, sizeof a->section, "%s", x->section);
    snprintf(a->encoding, sizeof a->encoding, "%s", x->encoding);
    a->size = x->size;
    return 1;
}

// The Content-ID without its angle brackets, into out.
static void bare_id(const char *id, char *out, size_t size)
{
    while (*id == ' ' || *id == '<')
        id++;
    size_t n = strlen(id);
    while (n > 0 && (id[n - 1] == '>' || id[n - 1] == ' '))
        n--;
    if (n >= size)
        n = size - 1;
    memcpy(out, id, n);
    out[n] = '\0';
}

static const mime_part_t *find_id(const mime_part_t *p, const char *want, bool fold)
{
    if (p->nkids == 0) {
        char id[64];
        bare_id(p->id, id, sizeof id);
        if (id[0] != '\0' && (fold ? strcasecmp(id, want) : strcmp(id, want)) == 0)
            return p;
        return NULL;
    }
    for (size_t i = 0; i < p->nkids; i++) {
        const mime_part_t *r = find_id(&p->kids[i], want, fold);
        if (r != NULL)
            return r;
    }
    return NULL;
}

const mime_part_t *body_find_cid(const mime_part_t *root, const char *url)
{
    if (root == NULL || url == NULL || strncasecmp(url, "cid:", 4) != 0)
        return NULL;
    char want[64];
    bare_id(url + 4, want, sizeof want);
    if (want[0] == '\0')
        return NULL;
    // RFC 2392 compares exactly; senders that change the case in the URL still get their picture.
    const mime_part_t *r = find_id(root, want, false);
    return r != NULL ? r : find_id(root, want, true);
}

bool body_has_remote_images(const char *html, size_t len)
{
    for (size_t i = 0; i + 4 < len; i++) {
        if (html[i] != '<' || strncasecmp(html + i + 1, "img", 3) != 0 || !isspace((unsigned char)html[i + 4]))
            continue;
        size_t e = i + 4;
        while (e < len && html[e] != '>')
            e++;
        for (size_t k = i + 4; k + 3 < e; k++) {
            if (strncasecmp(html + k, "src", 3) != 0 || !isspace((unsigned char)html[k - 1]))
                continue;
            size_t v = k + 3;
            while (v < e && isspace((unsigned char)html[v]))
                v++;
            if (v >= e || html[v] != '=')
                continue;
            v++;
            while (v < e && (isspace((unsigned char)html[v]) || html[v] == '"' || html[v] == '\''))
                v++;
            if (e - v >= 7 && (strncasecmp(html + v, "http://", 7) == 0
                               || (e - v >= 8 && strncasecmp(html + v, "https://", 8) == 0)))
                return true;
        }
    }
    return false;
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

// Writes text with every ASCII punctuation character escaped (CommonMark allows it for all of
// them), leading blanks of a line dropped (4 would make a code block), and a backslash break
// between two lines of text. Control characters other than the tab are dropped.
static void escape(out_t *o, const char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        size_t e = i;
        while (e < n && s[e] != '\n')
            e++;
        size_t a = i, b = e;
        while (a < b && (s[a] == ' ' || s[a] == '\t'))
            a++;
        while (b > a && (s[b - 1] == '\r' || s[b - 1] == ' ' || s[b - 1] == '\t'))
            b--;
        for (size_t k = a; k < b; k++) {
            unsigned char c = (unsigned char)s[k];
            if (c < 0x20 && c != '\t')
                continue;
            if (c < 0x80 && ispunct(c))
                put(o, "\\", 1);
            put(o, s + k, 1);
        }
        bool more = e < n;
        if (more) {
            size_t ns = e + 1, ne = ns;
            while (ne < n && s[ne] != '\n')
                ne++;
            bool next_text = false;
            for (size_t k = ns; k < ne; k++)
                if (s[k] != ' ' && s[k] != '\t' && s[k] != '\r')
                    next_text = true;
            if (b > a && next_text)
                puts_(o, "\\");
            puts_(o, "\n");
        }
        i = e + 1;
    }
}

static const char *const HEADERS[] = { "From", "To", "Cc", "Date", "Subject" };

// The decoded (UTF-8) value of a header. false: there is none.
static bool header_value(const char *hdrs, size_t hlen, const char *name, char *val, size_t size)
{
    char raw[1024];
    if (mime_header_get(hdrs, hlen, name, raw, sizeof raw) <= 0)
        return false;
    mime_decode_words(raw, val, size);
    return true;
}

// "12 KB" for the size the server reports; base64 makes a file a third bigger than it is.
static void size_text(const body_att_t *a, char *out, size_t size)
{
    unsigned long n = strcmp(a->encoding, "base64") == 0 ? (unsigned long)a->size / 4 * 3 : a->size;
    if (n >= 1024 * 1024)
        snprintf(out, size, "%lu.%lu MB", n >> 20, (n & 0xFFFFF) * 10 >> 20);
    else
        snprintf(out, size, "%lu KB", (n + 1023) >> 10);
}

// A hard break goes between two lines of the header block, never after the last one:
// at the end of a paragraph Markdown shows the backslash itself.
static void break_line(out_t *o)
{
    if (o->len > 0)
        puts_(o, "\\\n");
}

static void header_line(out_t *o, const char *hdrs, size_t hlen, const char *name)
{
    char val[1024];
    if (!header_value(hdrs, hlen, name, val, sizeof val))
        return;
    break_line(o);
    puts_(o, "**");
    puts_(o, name);
    puts_(o, ":** ");
    escape(o, val, strlen(val));
}

char *body_render(const char *hdrs, size_t hlen, const body_att_t *atts, size_t natts, const char *text)
{
    out_t o = { 0 };
    if (hdrs != NULL) {
        for (size_t i = 0; i < sizeof HEADERS / sizeof HEADERS[0]; i++)
            header_line(&o, hdrs, hlen, HEADERS[i]);
    }
    if (natts > 0) {
        break_line(&o);
        puts_(&o, "**Attachments:** ");
        for (size_t i = 0; i < natts; i++) {
            char sz[24], num[24];
            size_text(&atts[i], sz, sizeof sz);
            snprintf(num, sizeof num, "%zu", i);
            puts_(&o, i > 0 ? ", [" : "[");
            escape(&o, atts[i].name, strlen(atts[i].name));
            puts_(&o, " (");
            puts_(&o, sz);
            puts_(&o, ")](mail:save:");
            puts_(&o, num);
            puts_(&o, ")");
        }
    }
    if (hdrs != NULL || natts > 0)
        puts_(&o, "\n\n---\n\n");
    size_t n = strlen(text);
    bool cut = n > BODY_TEXT_MAX;
    if (cut) {
        n = BODY_TEXT_MAX;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)
            n--;
    }
    escape(&o, text, n);
    if (cut)
        puts_(&o, "\n\n*(The message is longer: the rest is not shown.)*\n");
    if (o.fail) {
        free(o.p);
        errno = ENOMEM;
        return NULL;
    }
    if (o.p == NULL)
        o.p = calloc(1, 1);
    return o.p;
}

// ---- HTML header block ----------------------------------------------------------------

// Text as HTML: markup characters as entities and every non-ASCII character as &#N; (the page
// that follows may have any charset, so the block stays ASCII).
static void html_text(out_t *o, const char *s)
{
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0';) {
        char buf[16];
        if (*p == '<') puts_(o, "&lt;"), p++;
        else if (*p == '>') puts_(o, "&gt;"), p++;
        else if (*p == '&') puts_(o, "&amp;"), p++;
        else if (*p == '"') puts_(o, "&quot;"), p++;
        else if (*p < 0x80) {
            if (*p >= 0x20 || *p == '\t')
                put(o, (const char *)p, 1);
            p++;
        } else {
            unsigned cp = 0xFFFD;
            int n = (*p & 0xE0) == 0xC0 ? 2 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xF8) == 0xF0 ? 4 : 1;
            if (n > 1) {
                cp = *p & (0xFF >> (n + 1));
                for (int k = 1; k < n; k++) {
                    if ((p[k] & 0xC0) != 0x80) {
                        cp = 0xFFFD;
                        n = k;
                        break;
                    }
                    cp = cp << 6 | (p[k] & 0x3F);
                }
            }
            snprintf(buf, sizeof buf, "&#%u;", cp);
            puts_(o, buf);
            p += n;
        }
    }
}

char *body_html_head(const char *hdrs, size_t hlen, const body_att_t *atts, size_t natts, bool images_bar)
{
    out_t o = { 0 };
    puts_(&o, "<div>");
    if (hdrs != NULL) {
        for (size_t i = 0; i < sizeof HEADERS / sizeof HEADERS[0]; i++) {
            char val[1024];
            if (!header_value(hdrs, hlen, HEADERS[i], val, sizeof val))
                continue;
            puts_(&o, "<b>");
            puts_(&o, HEADERS[i]);
            puts_(&o, ":</b> ");
            html_text(&o, val);
            puts_(&o, "<br>");
        }
    }
    if (natts > 0) {
        puts_(&o, "<b>Attachments:</b> ");
        for (size_t i = 0; i < natts; i++) {
            char sz[24], num[24];
            size_text(&atts[i], sz, sizeof sz);
            snprintf(num, sizeof num, "%zu", i);
            puts_(&o, i > 0 ? ", <a href=\"mail:save:" : "<a href=\"mail:save:");
            puts_(&o, num);
            puts_(&o, "\">");
            html_text(&o, atts[i].name);
            puts_(&o, " (");
            puts_(&o, sz);
            puts_(&o, ")</a>");
        }
        puts_(&o, "<br>");
    }
    if (images_bar)
        puts_(&o, "<i>Remote images are not loaded.</i> <a href=\"mail:images\">Load images</a><br>");
    puts_(&o, "</div><hr>\n");
    if (o.fail) {
        free(o.p);
        errno = ENOMEM;
        return NULL;
    }
    return o.p;
}

void body_stream_init(body_stream_t *st, const char *encoding)
{
    memset(st, 0, sizeof *st);
    if (strcmp(encoding, "base64") == 0) {
        st->kind = 1;
        mime_b64_init(&st->b64);
    } else if (strcmp(encoding, "quoted-printable") == 0) {
        st->kind = 2;
    }
}

long body_stream_feed(body_stream_t *st, const char *in, size_t len, uint8_t *out)
{
    if (st->kind == 0) {
        memcpy(out, in, len);
        return (long)len;
    }
    if (st->kind == 1) {
        long n = mime_b64_feed(&st->b64, in, len, out, len + 4);
        if (n < 0)
            errno = EILSEQ;
        return n;
    }
    size_t total = st->ncarry + len;
    char *buf = malloc(total + 1);
    if (buf == NULL) {
        errno = ENOMEM;
        return -1;
    }
    memcpy(buf, st->carry, st->ncarry);
    memcpy(buf + st->ncarry, in, len);
    size_t used;
    // out has len + 4 bytes and the carry is at most 3 bytes: the output fits.
    size_t n = mime_qp_decode(buf, total, out, len + 4, &used);
    st->ncarry = total - used;
    if (st->ncarry > sizeof st->carry)
        st->ncarry = sizeof st->carry;     // cannot happen: only a cut `=XX` or `=CRLF` is left
    memcpy(st->carry, buf + used, st->ncarry);
    free(buf);
    return (long)n;
}
