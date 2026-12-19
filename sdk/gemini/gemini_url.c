// gemini: URL parsing, formatting and resolving.
#include "gemini_url.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *gemini_url_scheme(const char *ref, char *buf, size_t size)
{
    if (!isalpha((unsigned char)ref[0]))
        return NULL;
    size_t n = 1;
    while (isalnum((unsigned char)ref[n]) || ref[n] == '+' || ref[n] == '-' || ref[n] == '.')
        n++;
    if (ref[n] != ':' || n + 1 > size)
        return NULL;
    for (size_t i = 0; i < n; i++)
        buf[i] = (char)tolower((unsigned char)ref[i]);
    buf[n] = '\0';
    return buf;
}

int gemini_url_parse(const char *text, gemini_url_t *u, const char **err)
{
    const char *dummy;
    if (err == NULL)
        err = &dummy;
    char scheme[16];
    if (gemini_url_scheme(text, scheme, sizeof scheme) == NULL || strcmp(scheme, "gemini") != 0 ||
        strncmp(text + 7, "//", 2) != 0) {
        *err = "not a gemini URL";
        return -1;
    }
    const char *p = text + 9;
    size_t alen = strcspn(p, "/?#");
    const char *rest = p + alen;
    if (memchr(p, '@', alen) != NULL) {
        *err = "userinfo not supported";
        return -1;
    }
    if (alen > 0 && p[0] == '[') {
        *err = "IPv6 not supported";
        return -1;
    }
    const char *colon = memchr(p, ':', alen);
    size_t hlen = colon != NULL ? (size_t)(colon - p) : alen;
    if (hlen == 0) {
        *err = "no host";
        return -1;
    }
    if (hlen >= sizeof u->host) {
        *err = "URL too long";
        return -1;
    }
    int port = GEMINI_PORT;
    if (colon != NULL) {
        const char *d = colon + 1;
        size_t dl = alen - hlen - 1;
        if (dl == 0 || dl > 5) {
            *err = "bad port";
            return -1;
        }
        port = 0;
        for (size_t i = 0; i < dl; i++) {
            if (!isdigit((unsigned char)d[i])) {
                *err = "bad port";
                return -1;
            }
            port = port * 10 + (d[i] - '0');
        }
        if (port < 1 || port > 65535) {
            *err = "bad port";
            return -1;
        }
    }
    size_t plen = strcspn(rest, "?#");
    const char *q = rest + plen;
    size_t qlen = 0;
    if (*q == '?') {
        q++;
        qlen = strcspn(q, "#");
    }
    if (plen >= sizeof u->path || qlen >= sizeof u->query) {
        *err = "URL too long";
        return -1;
    }
    for (size_t i = 0; i < hlen; i++)
        u->host[i] = (char)tolower((unsigned char)p[i]);
    u->host[hlen] = '\0';
    u->port = port;
    if (plen == 0) {
        strcpy(u->path, "/");
    } else {
        memcpy(u->path, rest, plen);
        u->path[plen] = '\0';
    }
    memcpy(u->query, q, qlen);
    u->query[qlen] = '\0';
    return 0;
}

size_t gemini_url_format(const gemini_url_t *u, char *buf, size_t size)
{
    char port[8] = "";
    if (u->port != GEMINI_PORT)
        snprintf(port, sizeof port, ":%d", u->port);
    return (size_t)snprintf(buf, size, "gemini://%s%s%s%s%s", u->host, port, u->path,
                            u->query[0] != '\0' ? "?" : "", u->query);
}

// RFC 3986 5.2.4 on a path that starts with '/': drops "." and resolves ".." (never above the root).
static void remove_dots(const char *in, char *out)
{
    size_t n = 0;
    out[0] = '\0';
    while (*in != '\0') {
        if (strncmp(in, "/./", 3) == 0) {
            in += 2;
        } else if (strcmp(in, "/.") == 0) {
            in = "/";
        } else if (strncmp(in, "/../", 4) == 0 || strcmp(in, "/..") == 0) {
            in += 3;
            if (*in == '\0')
                in = "/";
            while (n > 0 && out[n - 1] != '/')
                n--;
            if (n > 0)
                n--;
            out[n] = '\0';
        } else {
            size_t seg = 1 + strcspn(in + 1, "/");
            memcpy(out + n, in, seg);
            n += seg;
            out[n] = '\0';
            in += seg;
        }
    }
    if (n == 0)
        strcpy(out, "/");
}

int gemini_url_resolve(const gemini_url_t *base, const char *ref, char *out, size_t size)
{
    char scheme[16];
    size_t rl = strcspn(ref, "#");
    char r[2200];
    if (rl >= sizeof r)
        return -1;
    memcpy(r, ref, rl);
    r[rl] = '\0';

    gemini_url_t u = *base;
    if (gemini_url_scheme(r, scheme, sizeof scheme) != NULL) {
        if (strcmp(scheme, "gemini") != 0 || gemini_url_parse(r, &u, NULL) != 0) {
            if (strlen(r) + 1 > size)
                return -1;
            strcpy(out, r);
            return 0;
        }
        char clean[1024];
        remove_dots(u.path, clean);
        strcpy(u.path, clean);
    } else if (strncmp(r, "//", 2) == 0) {
        char tmp[2300];
        snprintf(tmp, sizeof tmp, "gemini:%s", r);
        if (gemini_url_parse(tmp, &u, NULL) != 0) {
            if (strlen(r) + 1 > size)
                return -1;
            strcpy(out, r);
            return 0;
        }
        char clean[1024];
        remove_dots(u.path, clean);
        strcpy(u.path, clean);
    } else if (r[0] == '\0') {
        // the base itself
    } else if (r[0] == '?') {
        if (strlen(r + 1) >= sizeof u.query)
            return -1;
        strcpy(u.query, r + 1);
    } else {
        size_t pl = strcspn(r, "?");
        char merged[2300];
        if (r[0] == '/') {
            snprintf(merged, sizeof merged, "%.*s", (int)pl, r);
        } else {
            const char *slash = strrchr(base->path, '/');
            size_t keep = slash != NULL ? (size_t)(slash - base->path) + 1 : 1;
            snprintf(merged, sizeof merged, "%.*s%.*s", (int)keep, base->path, (int)pl, r);
        }
        char clean[2300];
        remove_dots(merged, clean);
        const char *q = r[pl] == '?' ? r + pl + 1 : "";
        if (strlen(clean) >= sizeof u.path || strlen(q) >= sizeof u.query)
            return -1;
        strcpy(u.path, clean);
        strcpy(u.query, q);
    }
    size_t need = gemini_url_format(&u, out, size);
    return need + 1 > size ? -1 : 0;
}

void gemini_query_encode(const char *in, char *out, size_t size)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t n = 0;
    if (size == 0)
        return;
    for (; *in != '\0'; in++) {
        unsigned char c = (unsigned char)*in;
        int plain = isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~';
        size_t need = plain ? 1 : 3;
        if (n + need + 1 > size)
            break;
        if (plain) {
            out[n++] = (char)c;
        } else {
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15];
        }
    }
    out[n] = '\0';
}
