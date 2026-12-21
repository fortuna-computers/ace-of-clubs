// Message composer: see compose.h.
#include "compose.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "b64.h"

#define CRLF "\r\n"

// ---- small helpers ----

static int add(mbuf_t *b, const char *s)
{
    return mbuf_append(b, s, strlen(s));
}

static int addf(mbuf_t *b, const char *fmt, const char *a, const char *c)
{
    int n = snprintf(NULL, 0, fmt, a, c);
    char *t = malloc((size_t)n + 1);
    if (t == NULL)
        return -1;
    snprintf(t, (size_t)n + 1, fmt, a, c);
    int rc = add(b, t);
    free(t);
    return rc;
}

static bool is_ascii(const char *s)
{
    for (; *s != '\0'; s++)
        if ((unsigned char)*s >= 0x80 || (unsigned char)*s < 0x20)
            return false;
    return true;
}

static void set_err(char *err, size_t n, const char *fmt, const char *a)
{
    if (err != NULL && n > 0)
        snprintf(err, n, fmt, a);
}

// Strips CR and LF (header injection) and returns a malloc'd copy.
static char *header_safe(const char *s)
{
    char *r = strdup(s != NULL ? s : "");
    if (r == NULL)
        return NULL;
    for (char *p = r; *p != '\0'; p++)
        if (*p == '\r' || *p == '\n')
            *p = ' ';
    return r;
}

// ---- RFC 2047 ----

// Appends text as encoded words (`=?UTF-8?B?...?=`), several when long, joined
// by CRLF and a space. Cuts at UTF-8 character boundaries.
static int encode_words(mbuf_t *b, const char *s)
{
    size_t n = strlen(s), i = 0;
    bool first = true;
    while (i < n) {
        size_t take = 42;       // 56 base64 characters: a word is at most 70 characters
        if (i + take >= n)
            take = n - i;
        else
            while (take > 0 && ((unsigned char)s[i + take] & 0xC0) == 0x80)
                take--;
        if (take == 0)
            take = n - i > 42 ? 42 : n - i;
        char enc[B64_LEN(48) + 1];
        b64_encode((const uint8_t *)s + i, take, enc);
        if (!first && add(b, CRLF " ") != 0)
            return -1;
        if (add(b, "=?UTF-8?B?") != 0 || add(b, enc) != 0 || add(b, "?=") != 0)
            return -1;
        first = false;
        i += take;
    }
    return 0;
}

// A header value: as it is when plain ASCII, else encoded words.
static int add_text(mbuf_t *b, const char *s)
{
    return is_ascii(s) ? add(b, s) : encode_words(b, s);
}

// A display name: a quoted string when ASCII (with specials), else encoded words.
static int add_name(mbuf_t *b, const char *name)
{
    if (!is_ascii(name))
        return encode_words(b, name);
    bool plain = true;
    for (const char *p = name; *p != '\0'; p++)
        if (!isalnum((unsigned char)*p) && *p != ' ' && *p != '.' && *p != '-' && *p != '_')
            plain = false;
    if (plain)
        return add(b, name);
    if (add(b, "\"") != 0)
        return -1;
    for (const char *p = name; *p != '\0'; p++) {
        if ((*p == '"' || *p == '\\') && add(b, "\\") != 0)
            return -1;
        if (mbuf_append(b, p, 1) != 0)
            return -1;
    }
    return add(b, "\"");
}

static int add_mailbox(mbuf_t *b, const char *name, const char *addr)
{
    if (name != NULL && name[0] != '\0') {
        if (add_name(b, name) != 0 || add(b, " <") != 0 || add(b, addr) != 0)
            return -1;
        return add(b, ">");
    }
    return add(b, addr);
}

static int add_addr_header(mbuf_t *b, const char *hdr, const compose_addr_t *a, size_t n)
{
    if (add(b, hdr) != 0 || add(b, ": ") != 0)
        return -1;
    for (size_t i = 0; i < n; i++) {
        if (i > 0 && add(b, "," CRLF " ") != 0)
            return -1;
        if (add_mailbox(b, a[i].name, a[i].addr) != 0)
            return -1;
    }
    return add(b, CRLF);
}

// ---- address lists ----

static bool addr_valid(const char *a)
{
    const char *at = strchr(a, '@');
    if (at == NULL || at == a || at[1] == '\0' || strchr(at + 1, '@') != NULL)
        return false;
    for (const char *p = a; *p != '\0'; p++)
        if ((unsigned char)*p <= ' ' || *p == '<' || *p == '>' || *p == '"' || *p == ',' || *p == '(' || *p == ')')
            return false;
    return true;
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    char *p = s;
    while (isspace((unsigned char)*p))
        p++;
    memmove(s, p, strlen(p) + 1);
}

// One entry (no separators inside it except in quotes): text is modified.
static int parse_one(char *text, compose_addr_t *o)
{
    char name[sizeof o->name] = "";
    char rest[512];
    size_t nl = 0, rl = 0;
    bool inq = false;
    int paren = 0;
    char addr_in[256] = "";
    bool have_angle = false;
    for (const char *p = text; *p != '\0'; p++) {
        if (inq) {
            if (*p == '\\' && p[1] != '\0')
                p++;
            else if (*p == '"') {
                inq = false;
                continue;
            }
            if (nl + 1 < sizeof name)
                name[nl++] = *p;
            continue;
        }
        if (paren > 0) {
            if (*p == '(')
                paren++;
            else if (*p == ')')
                paren--;
            continue;
        }
        if (*p == '"') {
            inq = true;
        } else if (*p == '(') {
            paren++;
        } else if (*p == '<') {
            const char *e = strchr(p, '>');
            if (e == NULL || (size_t)(e - p) > sizeof addr_in)
                return -1;
            memcpy(addr_in, p + 1, (size_t)(e - p - 1));
            addr_in[e - p - 1] = '\0';
            have_angle = true;
            p = e;
        } else if (rl + 1 < sizeof rest) {
            rest[rl++] = *p;
        }
    }
    name[nl] = '\0';
    rest[rl] = '\0';
    trim(rest);
    trim(addr_in);
    // an address that does not fit is an error, never a cut one (it would go to someone else)
    if (have_angle) {
        if (name[0] == '\0')
            snprintf(name, sizeof name, "%.*s", (int)sizeof name - 1, rest);   // unquoted: Name <a@b>
    } else {
        if (strlen(rest) >= sizeof addr_in)
            return -1;
        memcpy(addr_in, rest, strlen(rest) + 1);
    }
    trim(name);
    if (!addr_valid(addr_in))
        return -1;
    snprintf(o->name, sizeof o->name, "%s", name);
    snprintf(o->addr, sizeof o->addr, "%s", addr_in);
    return 0;
}

int compose_parse_addrs(const char *list, compose_addr_t *out, size_t max)
{
    size_t n = 0;
    if (list == NULL)
        return 0;
    size_t len = strlen(list);
    char *copy = malloc(len + 1);
    if (copy == NULL) {
        errno = ENOMEM;
        return -1;
    }
    size_t start = 0;
    bool inq = false;
    int rc = 0;
    for (size_t i = 0; i <= len && rc == 0; i++) {
        if (i < len && list[i] == '\\' && inq) {
            i++;
            continue;
        }
        if (i < len && list[i] == '"')
            inq = !inq;
        if (i == len || (!inq && (list[i] == ',' || list[i] == ';'))) {
            size_t l = i - start;
            memcpy(copy, list + start, l);
            copy[l] = '\0';
            start = i + 1;
            bool blank = true;
            for (size_t k = 0; k < l; k++)
                if (!isspace((unsigned char)copy[k]))
                    blank = false;
            if (blank)
                continue;       // empty entry ("a@b,, c@d" or a trailing comma)
            if (n >= max) {
                errno = E2BIG;
                rc = -1;
            } else if (parse_one(copy, &out[n]) != 0) {
                errno = EINVAL;
                rc = -1;
            } else {
                n++;
            }
        }
    }
    free(copy);
    return rc == 0 ? (int)n : -1;
}

// ---- date, ids ----

static void rfc5322_date(time_t t, char *out, size_t n)
{
    struct tm tm;
    localtime_r(&t, &tm);
    // Names by hand: strftime's %a/%b follow the locale
    static const char *const day[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *const mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char zone[8];
    strftime(zone, sizeof zone, "%z", &tm);
    snprintf(out, n, "%s, %d %s %d %02d:%02d:%02d %s", day[tm.tm_wday], tm.tm_mday, mon[tm.tm_mon],
             tm.tm_year + 1900, tm.tm_hour, tm.tm_min, tm.tm_sec, zone[0] != '\0' ? zone : "+0000");
}

static void random_hex(char *out, size_t bytes)
{
    uint8_t r[16];
    if (bytes > sizeof r)
        bytes = sizeof r;
    if (getentropy(r, bytes) != 0) {
        // no entropy: still unique enough for an id (time and address of a local)
        uint32_t seed = (uint32_t)time(NULL) ^ (uint32_t)(uintptr_t)r;
        for (size_t i = 0; i < bytes; i++) {
            seed = seed * 1664525u + 1013904223u;
            r[i] = (uint8_t)(seed >> 24);
        }
    }
    for (size_t i = 0; i < bytes; i++)
        sprintf(out + 2 * i, "%02x", r[i]);
}

// ---- body encodings ----

// 7bit when every line is at most 78 bytes and the text is ASCII (no NUL), else QP.
static bool needs_qp(const char *s)
{
    size_t col = 0;
    for (; *s != '\0'; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch >= 0x80 || (ch < 0x20 && ch != '\n' && ch != '\r' && ch != '\t'))
            return true;
        if (ch == '\n')
            col = 0;
        else if (++col > 78)
            return true;
    }
    return false;
}

// Appends text with CRLF line ends (7bit).
static int add_7bit(mbuf_t *b, const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == '\r')
            continue;
        if (*s == '\n') {
            if (add(b, CRLF) != 0)
                return -1;
        } else if (mbuf_append(b, s, 1) != 0) {
            return -1;
        }
    }
    return 0;
}

// Quoted-printable (RFC 2045): lines of at most 76 characters, `=` and 8-bit bytes
// as =XX, white space at the end of a line encoded, CRLF line ends.
static int add_qp(mbuf_t *b, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t col = 0;
    for (const char *p = s; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r')
            continue;
        if (ch == '\n') {
            if (add(b, CRLF) != 0)
                return -1;
            col = 0;
            continue;
        }
        char tok[4];
        size_t tl;
        // a blank is encoded when only blanks follow it on the line
        const char *q = p + 1;
        while (*q == ' ' || *q == '\t')
            q++;
        bool eol = *q == '\0' || *q == '\n' || (*q == '\r' && q[1] == '\n');
        bool plain = (ch >= 33 && ch <= 126 && ch != '=') || ((ch == ' ' || ch == '\t') && !eol);
        if (plain) {
            tok[0] = (char)ch;
            tl = 1;
        } else {
            tok[0] = '=';
            tok[1] = hex[ch >> 4];
            tok[2] = hex[ch & 15];
            tl = 3;
        }
        // a soft break leaves room for the "=" (76 columns in all)
        if (col + tl > 75 && !(col + tl == 76 && eol)) {
            if (add(b, "=" CRLF) != 0)
                return -1;
            col = 0;
        }
        if (mbuf_append(b, tok, tl) != 0)
            return -1;
        col += tl;
    }
    return 0;
}

// ---- content types ----

const char *compose_mime_type(const char *filename)
{
    static const struct { const char *ext, *type; } map[] = {
        { "txt", "text/plain" }, { "md", "text/markdown" }, { "html", "text/html" }, { "htm", "text/html" },
        { "csv", "text/csv" }, { "c", "text/plain" }, { "h", "text/plain" }, { "lua", "text/plain" },
        { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" },
        { "bmp", "image/bmp" }, { "svg", "image/svg+xml" }, { "pdf", "application/pdf" },
        { "zip", "application/zip" }, { "gz", "application/gzip" }, { "tar", "application/x-tar" },
        { "json", "application/json" }, { "xml", "application/xml" },
        { "wav", "audio/wav" }, { "mp3", "audio/mpeg" }, { "mid", "audio/midi" }, { "mod", "audio/x-mod" },
    };
    const char *dot = strrchr(filename, '.');
    const char *slash = strrchr(filename, '/');
    if (dot == NULL || (slash != NULL && dot < slash) || dot[1] == '\0')
        return "application/octet-stream";
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (strcasecmp(dot + 1, map[i].ext) == 0)
            return map[i].type;
    return "application/octet-stream";
}

// A file name as a parameter: quoted when ASCII, else RFC 2231 (`name*=UTF-8''%C3%A9`).
static int add_filename_param(mbuf_t *b, const char *param, const char *fn)
{
    if (is_ascii(fn)) {
        if (add(b, param) != 0 || add(b, "=\"") != 0)
            return -1;
        for (const char *p = fn; *p != '\0'; p++) {
            if ((*p == '"' || *p == '\\') && add(b, "\\") != 0)
                return -1;
            if (mbuf_append(b, p, 1) != 0)
                return -1;
        }
        return add(b, "\"");
    }
    if (add(b, param) != 0 || add(b, "*=UTF-8''") != 0)
        return -1;
    for (const unsigned char *p = (const unsigned char *)fn; *p != '\0'; p++) {
        char t[4];
        if (isalnum(*p) || *p == '.' || *p == '-' || *p == '_')
            snprintf(t, sizeof t, "%c", *p);
        else
            snprintf(t, sizeof t, "%%%02X", *p);
        if (add(b, t) != 0)
            return -1;
    }
    return 0;
}

// base64 of a file, 76 columns, CRLF. Returns the raw size read, or -1.
static long add_file_b64(mbuf_t *b, const char *path, size_t budget, char *err, size_t errlen)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        int e = errno;
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "attachment %.200s: %s", path, strerror(e));
        errno = e;
        return -1;
    }
    uint8_t chunk[57 * 8];      // a multiple of 57 raw bytes = whole 76-column lines
    size_t total = 0, r;
    while ((r = fread(chunk, 1, sizeof chunk, f)) > 0) {
        total += r;
        if (total > budget) {
            if (err != NULL && errlen > 0)
                snprintf(err, errlen, "attachment %.200s: too big (the limit is %u KB in all)", path, COMPOSE_MAX_ATTACH / 1024);
            fclose(f);
            errno = EFBIG;
            return -1;
        }
        for (size_t o = 0; o < r; o += 57) {
            size_t n = r - o < 57 ? r - o : 57;
            char line[80];
            b64_encode(chunk + o, n, line);
            if (add(b, line) != 0 || add(b, CRLF) != 0) {
                fclose(f);
                errno = ENOMEM;
                return -1;
            }
        }
    }
    int bad = ferror(f);
    fclose(f);
    if (bad) {
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "attachment %.200s: read error", path);
        errno = EIO;
        return -1;
    }
    return (long)total;
}

// base64 of a memory block, 76 columns, CRLF. Returns the size, or -1 with errno
// (EFBIG over the budget, ENOMEM).
static long add_mem_b64(mbuf_t *b, const char *name, const uint8_t *data, size_t len, size_t budget,
                        char *err, size_t errlen)
{
    if (len > budget) {
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "attachment %.200s: too big (the limit is %u KB in all)", name, COMPOSE_MAX_ATTACH / 1024);
        errno = EFBIG;
        return -1;
    }
    for (size_t o = 0; o < len; o += 57) {
        size_t n = len - o < 57 ? len - o : 57;
        char line[80];
        b64_encode(data + o, n, line);
        if (add(b, line) != 0 || add(b, CRLF) != 0) {
            errno = ENOMEM;
            return -1;
        }
    }
    return (long)len;
}

// The part's boundary line and headers, up to the blank line before the data.
static int add_attach_headers(mbuf_t *b, const char *bnd, const char *type, const char *name)
{
    return addf(b, "--=_ace_%s" CRLF, bnd, "") != 0 || addf(b, "Content-Type: %s; ", type, "") != 0
           || add_filename_param(b, "name", name) != 0
           || add(b, CRLF "Content-Transfer-Encoding: base64" CRLF "Content-Disposition: attachment; ") != 0
           || add_filename_param(b, "filename", name) != 0 || add(b, CRLF CRLF) != 0;
}

// ---- the message ----

static int add_body_part_headers(mbuf_t *b, bool qp)
{
    return add(b, "Content-Type: text/plain; charset=utf-8" CRLF
                  "Content-Transfer-Encoding: ") != 0
           || add(b, qp ? "quoted-printable" CRLF : "7bit" CRLF) != 0;
}

int compose_build(const compose_t *c, mbuf_t *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof *out);
    compose_addr_t to[32], cc[32];
    int nto = 0, ncc = 0;
    char *subject = NULL, *irt = NULL, *refs = NULL, *fname = NULL, *mid = NULL, *groups = NULL;
    int e = 0;
    if (c->from_addr == NULL || !addr_valid(c->from_addr)) {
        set_err(err, errlen, "bad sender address \"%.100s\"", c->from_addr != NULL ? c->from_addr : "");
        errno = EINVAL;
        return -1;
    }
    nto = compose_parse_addrs(c->to, to, 32);
    if (nto < 0) {
        set_err(err, errlen, "bad address in To: \"%.100s\"", c->to != NULL ? c->to : "");
        return -1;
    }
    ncc = compose_parse_addrs(c->cc, cc, 32);
    if (ncc < 0) {
        set_err(err, errlen, "bad address in Cc: \"%.100s\"", c->cc != NULL ? c->cc : "");
        return -1;
    }
    bool news = c->newsgroups != NULL && c->newsgroups[0] != '\0';
    if (nto + ncc == 0 && !c->draft && !news) {
        set_err(err, errlen, "no recipient%s", "");
        errno = EINVAL;
        return -1;
    }
    subject = header_safe(c->subject);
    irt = header_safe(c->in_reply_to);
    refs = header_safe(c->references != NULL && c->references[0] != '\0' ? c->references : c->in_reply_to);
    fname = header_safe(c->from_name);
    mid = header_safe(c->message_id);
    groups = header_safe(news ? c->newsgroups : NULL);
    if (subject == NULL || irt == NULL || refs == NULL || fname == NULL || mid == NULL || groups == NULL) {
        e = ENOMEM;
        goto done;
    }

    char date[64], id[40], bnd[40];
    rfc5322_date(c->now != 0 ? c->now : time(NULL), date, sizeof date);
    random_hex(id, 12);
    random_hex(bnd, 12);

    const char *body = c->body != NULL ? c->body : "";
    bool qp = needs_qp(body);

    if (addf(out, "Date: %s" CRLF, date, "") != 0
        || (mid[0] != '\0' ? addf(out, "Message-ID: %s" CRLF, mid, "") : addf(out, "Message-ID: <%s@ace>" CRLF, id, "")) != 0
        || add(out, "From: ") != 0 || add_mailbox(out, fname, c->from_addr) != 0 || add(out, CRLF) != 0)
        goto nomem;
    if (news && addf(out, "Newsgroups: %s" CRLF, groups, "") != 0)
        goto nomem;
    if (nto > 0 && add_addr_header(out, "To", to, (size_t)nto) != 0)
        goto nomem;
    if (ncc > 0 && add_addr_header(out, "Cc", cc, (size_t)ncc) != 0)
        goto nomem;
    if (add(out, "Subject: ") != 0 || add_text(out, subject) != 0 || add(out, CRLF) != 0)
        goto nomem;
    if (irt[0] != '\0' && (addf(out, "In-Reply-To: %s" CRLF, irt, "") != 0 || addf(out, "References: %s" CRLF, refs, "") != 0))
        goto nomem;
    if (add(out, "MIME-Version: 1.0" CRLF) != 0)
        goto nomem;

    if (c->nattach + c->nparts == 0) {
        if (add_body_part_headers(out, qp) != 0 || add(out, CRLF) != 0)
            goto nomem;
        if ((qp ? add_qp(out, body) : add_7bit(out, body)) != 0)
            goto nomem;
        if (out->len < 2 || memcmp(out->p + out->len - 2, CRLF, 2) != 0)
            if (add(out, CRLF) != 0)
                goto nomem;
    } else {
        if (addf(out, "Content-Type: multipart/mixed; boundary=\"=_ace_%s\"" CRLF CRLF, bnd, "") != 0
            || add(out, "This is a multi-part message in MIME format." CRLF) != 0
            || addf(out, CRLF "--=_ace_%s" CRLF, bnd, "") != 0 || add_body_part_headers(out, qp) != 0
            || add(out, CRLF) != 0)
            goto nomem;
        if ((qp ? add_qp(out, body) : add_7bit(out, body)) != 0)
            goto nomem;
        if (out->len < 2 || memcmp(out->p + out->len - 2, CRLF, 2) != 0)
            if (add(out, CRLF) != 0)
                goto nomem;
        size_t budget = COMPOSE_MAX_ATTACH;
        for (size_t i = 0; i < c->nattach; i++) {
            const char *path = c->attach[i];
            const char *base = strrchr(path, '/');
            base = base != NULL ? base + 1 : path;
            if (add_attach_headers(out, bnd, compose_mime_type(base), base) != 0)
                goto nomem;
            long n = add_file_b64(out, path, budget, err, errlen);
            if (n < 0) {
                e = errno;
                goto done;
            }
            budget -= (size_t)n;
        }
        for (size_t i = 0; i < c->nparts; i++) {
            const compose_part_t *pt = &c->parts[i];
            const char *name = pt->name != NULL && pt->name[0] != '\0' ? pt->name : "attachment";
            if (add_attach_headers(out, bnd, pt->type != NULL ? pt->type : compose_mime_type(name), name) != 0)
                goto nomem;
            long n = add_mem_b64(out, name, pt->data, pt->len, budget, err, errlen);
            if (n < 0) {
                e = errno;
                goto done;
            }
            budget -= (size_t)n;
        }
        if (addf(out, "--=_ace_%s--" CRLF, bnd, "") != 0)
            goto nomem;
    }
    goto done;
nomem:
    e = ENOMEM;
    set_err(err, errlen, "out of memory%s", "");
done:
    free(subject);
    free(irt);
    free(refs);
    free(fname);
    free(mid);
    free(groups);
    if (e != 0) {
        mbuf_free(out);
        errno = e;
        return -1;
    }
    return 0;
}

// ---- reply and forward ----

char *compose_reply_quote(const char *date, const char *who, const char *body)
{
    mbuf_t b = { 0 };
    char head[400];
    snprintf(head, sizeof head, "On %s, %s wrote:\n", date != NULL ? date : "", who != NULL ? who : "");
    if (add(&b, head) != 0)
        goto fail;
    const char *p = body != NULL ? body : "";
    while (*p != '\0') {
        const char *e = strchr(p, '\n');
        size_t l = e != NULL ? (size_t)(e - p) : strlen(p);
        if (l > 0 && p[l - 1] == '\r')
            l--;
        bool quoted = l > 0 && p[0] == '>';
        if (add(&b, l == 0 ? ">" : quoted ? ">" : "> ") != 0 || mbuf_append(&b, p, l) != 0 || add(&b, "\n") != 0)
            goto fail;
        p = e != NULL ? e + 1 : p + strlen(p);
    }
    return b.p;                 // never NULL: the head was appended
fail:
    mbuf_free(&b);
    return NULL;
}

char *compose_forward(const char *from, const char *date, const char *subject, const char *to,
                      const char *body)
{
    mbuf_t b = { 0 };
    char *f = header_safe(from), *d = header_safe(date), *s = header_safe(subject), *t = header_safe(to);
    char *r = NULL;
    if (f == NULL || d == NULL || s == NULL || t == NULL)
        goto out;
    if (add(&b, "---------- Forwarded message ----------\n") != 0 || addf(&b, "From: %s\n", f, "") != 0
        || addf(&b, "Date: %s\n", d, "") != 0 || addf(&b, "Subject: %s\n", s, "") != 0
        || addf(&b, "To: %s\n\n", t, "") != 0 || add(&b, body != NULL ? body : "") != 0) {
        mbuf_free(&b);
        goto out;
    }
    r = b.p;
out:
    free(f);
    free(d);
    free(s);
    free(t);
    return r;
}
