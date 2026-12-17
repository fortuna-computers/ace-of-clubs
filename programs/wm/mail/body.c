// body: see body.h.
#include "body.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

const mime_part_t *body_pick(const mime_part_t *root, bool *html)
{
    *html = false;
    if (root == NULL)
        return NULL;
    const mime_part_t *p = pick(root, "text", "plain");
    if (p != NULL)
        return p;
    p = pick(root, "text", "html");
    *html = p != NULL;
    return p;
}

char *body_decode(const mime_part_t *p, const char *raw, size_t len, bool html)
{
    uint8_t *bin = malloc(len + 4);
    if (bin == NULL)
        return NULL;
    size_t n;
    if (strcmp(p->encoding, "base64") == 0) {
        long r = mime_b64_decode(raw, len, bin, len + 4);
        if (r < 0) {
            free(bin);
            errno = EILSEQ;
            return NULL;
        }
        n = (size_t)r;
    } else if (strcmp(p->encoding, "quoted-printable") == 0) {
        size_t used;
        n = mime_qp_decode(raw, len, bin, len + 4, &used);
    } else {
        memcpy(bin, raw, len);
        n = len;
    }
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
    if (html) {
        char *plain = malloc((size_t)r + 1);
        if (plain == NULL) {
            free(text);
            return NULL;
        }
        mime_strip_html(text, (size_t)r, plain, (size_t)r + 1);
        free(text);
        return plain;
    }
    return text;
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

static void header_line(out_t *o, const char *hdrs, size_t hlen, const char *name)
{
    char raw[1024], val[1024];
    if (mime_header_get(hdrs, hlen, name, raw, sizeof raw) <= 0)
        return;
    mime_decode_words(raw, val, sizeof val);
    puts_(o, "**");
    puts_(o, name);
    puts_(o, ":** ");
    escape(o, val, strlen(val));
    puts_(o, "\\\n");
}

char *body_render(const char *hdrs, size_t hlen, const char *text)
{
    out_t o = { 0 };
    if (hdrs != NULL) {
        header_line(&o, hdrs, hlen, "From");
        header_line(&o, hdrs, hlen, "To");
        header_line(&o, hdrs, hlen, "Cc");
        header_line(&o, hdrs, hlen, "Date");
        header_line(&o, hdrs, hlen, "Subject");
        puts_(&o, "\n\n---\n\n");
    }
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

// ---- Dates ------------------------------------------------------------------------------

static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int yoe = (int)(y - era * 400);
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

int64_t body_parse_internaldate(const char *s)
{
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    while (*s == ' ')
        s++;
    int d, y, hh, mm, ss, off = 0;
    char mon[4] = "";
    if (sscanf(s, "%d-%3[A-Za-z]-%d %d:%d:%d", &d, mon, &y, &hh, &mm, &ss) != 6)
        return 0;
    int m = 0;
    for (int i = 0; i < 12; i++)
        if (strncasecmp(mon, months[i], 3) == 0)
            m = i + 1;
    if (m == 0 || d < 1 || d > 31 || hh > 23 || mm > 59 || ss > 60)
        return 0;
    const char *z = strchr(s, ' ');
    z = z != NULL ? strchr(z + 1, ' ') : NULL;
    if (z != NULL && (z[1] == '+' || z[1] == '-')) {
        int v = atoi(z + 2);
        off = (v / 100) * 3600 + (v % 100) * 60;
        if (z[1] == '-')
            off = -off;
    }
    return days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss - off;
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
