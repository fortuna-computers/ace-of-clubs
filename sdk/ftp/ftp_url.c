// FTP URLs (see ftp_url.h).
#include "ftp_url.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Percent-decode text[0..len) into out (size bytes). 0, or -1 with errno.
static int decode(const char *text, size_t len, char *out, size_t size)
{
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '%') {
            int h, l;
            if (i + 2 >= len) { errno = EINVAL; return -1; }
            h = hexval(text[i + 1]);
            l = hexval(text[i + 2]);
            if (h < 0 || l < 0) { errno = EINVAL; return -1; }
            c = (unsigned char)(h * 16 + l);
            i += 2;
            if (c == 0 || c == '\r' || c == '\n') { errno = EINVAL; return -1; }
        }
        if (o + 1 >= size) { errno = ENAMETOOLONG; return -1; }
        out[o++] = (char)c;
    }
    out[o] = 0;
    return 0;
}

int ftp_url_parse(const char *text, ftp_url_t *u)
{
    memset(u, 0, sizeof *u);
    if (strncasecmp(text, "ftp://", 6) != 0) { errno = EINVAL; return -1; }
    const char *p = text + 6;
    const char *slash = strchr(p, '/');
    size_t alen = slash ? (size_t)(slash - p) : strlen(p);

    // The authority ends at the first '/'; user info ends at the last '@' in it.
    const char *at = NULL;
    for (size_t i = 0; i < alen; i++)
        if (p[i] == '@') at = p + i;
    const char *host = p;
    if (at) {
        const char *colon = memchr(p, ':', (size_t)(at - p));
        size_t ulen = colon ? (size_t)(colon - p) : (size_t)(at - p);
        if (decode(p, ulen, u->user, sizeof u->user) < 0) return -1;
        if (colon && decode(colon + 1, (size_t)(at - colon - 1), u->pass, sizeof u->pass) < 0)
            return -1;
        host = at + 1;
    }
    size_t hostport = (size_t)(p + alen - host);
    const char *port = NULL;
    size_t hlen;
    if (hostport > 0 && host[0] == '[') {
        const char *close = memchr(host, ']', hostport);
        if (!close) { errno = EINVAL; return -1; }
        hlen = (size_t)(close - host - 1);
        host++;
        const char *rest = close + 1;
        if (rest < p + alen) {
            if (*rest != ':') { errno = EINVAL; return -1; }
            port = rest + 1;
        }
    } else {
        const char *colon = memchr(host, ':', hostport);
        hlen = colon ? (size_t)(colon - host) : hostport;
        if (colon) port = colon + 1;
    }
    if (hlen == 0) { errno = EINVAL; return -1; }
    if (hlen >= sizeof u->host) { errno = ENAMETOOLONG; return -1; }
    memcpy(u->host, host, hlen);

    u->port = FTP_PORT;
    if (port) {
        size_t plen = (size_t)(p + alen - port);
        long v = 0;
        if (plen == 0 || plen > 5) { errno = EINVAL; return -1; }
        for (size_t i = 0; i < plen; i++) {
            if (!isdigit((unsigned char)port[i])) { errno = EINVAL; return -1; }
            v = v * 10 + (port[i] - '0');
        }
        if (v < 1 || v > 65535) { errno = EINVAL; return -1; }
        u->port = (int)v;
    }

    const char *path = slash ? slash : "/";
    for (const char *q = path; *q; q++)   // no strcasestr in the board's C library
        if (*q == ';' && strncasecmp(q, ";type=", 6) == 0) { errno = EINVAL; return -1; }
    if (decode(path, strlen(path), u->path, sizeof u->path) < 0) return -1;
    size_t n = strlen(u->path);
    u->dir = !slash || n == 0 || u->path[n - 1] == '/';
    return 0;
}

static int put(char *out, size_t size, size_t *o, const char *s)
{
    size_t n = strlen(s);
    if (*o + n + 1 > size) { errno = ENAMETOOLONG; return -1; }
    memcpy(out + *o, s, n + 1);
    *o += n;
    return 0;
}

int ftp_url_format(const ftp_url_t *u, char *out, size_t size)
{
    size_t o = 0;
    char buf[16];
    if (size == 0) { errno = ENAMETOOLONG; return -1; }
    out[0] = 0;
    if (put(out, size, &o, "ftp://") < 0) return -1;
    if (u->user[0]) {
        // The user name and the password are encoded like the path, plus ':' and '@'.
        for (int field = 0; field < 2; field++) {
            const char *text = field == 0 ? u->user : u->pass;
            if (field == 1) {
                if (!text[0]) break;
                if (put(out, size, &o, ":") < 0) return -1;
            }
            for (const char *s = text; *s; s++) {
                unsigned char c = (unsigned char)*s;
                if (c <= 32 || c >= 127 || c == '%' || c == ':' || c == '@' || c == '/')
                    snprintf(buf, sizeof buf, "%%%02X", c);
                else { buf[0] = (char)c; buf[1] = 0; }
                if (put(out, size, &o, buf) < 0) return -1;
            }
        }
        if (put(out, size, &o, "@") < 0) return -1;
    }
    bool v6 = strchr(u->host, ':') != NULL;
    if (v6 && put(out, size, &o, "[") < 0) return -1;
    if (put(out, size, &o, u->host) < 0) return -1;
    if (v6 && put(out, size, &o, "]") < 0) return -1;
    if (u->port != FTP_PORT && u->port != 0) {
        snprintf(buf, sizeof buf, ":%d", u->port);
        if (put(out, size, &o, buf) < 0) return -1;
    }
    for (const char *s = u->path[0] ? u->path : "/"; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c <= 32 || c >= 127 || c == '%' || c == '?' || c == '#' || c == ';')
            snprintf(buf, sizeof buf, "%%%02X", c);
        else { buf[0] = (char)c; buf[1] = 0; }
        if (put(out, size, &o, buf) < 0) return -1;
    }
    return 0;
}
