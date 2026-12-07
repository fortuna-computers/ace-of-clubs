#include "url.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int scheme_char(int c, int first)
{
    return isalpha(c) || (!first && (isdigit(c) || c == '+' || c == '-' || c == '.'));
}

// Length of a leading "scheme://", 0 if the text has none.
static size_t scheme_len(const char *text)
{
    size_t i = 0;
    while (text[i] != '\0' && scheme_char((unsigned char)text[i], i == 0))
        i++;
    return i > 0 && strncmp(text + i, "://", 3) == 0 ? i : 0;
}

// The last '/' in the first n bytes of s, or NULL.
static const char *last_slash(const char *s, size_t n)
{
    while (n > 0)
        if (s[--n] == '/')
            return s + n;
    return NULL;
}

static int has_bad_chars(const char *s)
{
    for (; *s != '\0'; s++)
        if ((unsigned char)*s <= ' ' || *s == 0x7f)
            return 1;
    return 0;
}

// A whole decimal port 1..65535, or -1.
static int parse_port(const char *s, size_t n)
{
    if (n == 0 || n > 5)
        return -1;
    int v = 0;
    for (size_t i = 0; i < n; i++) {
        if (!isdigit((unsigned char)s[i]))
            return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v >= 1 && v <= 65535 ? v : -1;
}

int url_default_port(const url_t *u)
{
    return strcmp(u->scheme, "https") == 0 ? 443 : 80;
}

int url_parse(const char *text, url_t *u)
{
    memset(u, 0, sizeof *u);
    if (has_bad_chars(text))
        return URL_BAD;
    size_t sl = scheme_len(text);
    if (sl > 0) {
        size_t n = sl < sizeof u->scheme ? sl : sizeof u->scheme - 1;
        for (size_t i = 0; i < n; i++)
            u->scheme[i] = (char)tolower((unsigned char)text[i]);
        if (!(strcmp(u->scheme, "http") == 0 && sl == 4)
            && !(strcmp(u->scheme, "https") == 0 && sl == 5))
            return URL_SCHEME;
        text += sl + 3;
    } else {
        strcpy(u->scheme, "http");
    }

    size_t alen = strcspn(text, "/?#");
    const char *auth = text;
    if (memchr(auth, '@', alen) != NULL)
        return URL_CREDS;
    const char *rest = text + alen;

    const char *port_text = NULL;
    size_t host_len;
    if (auth[0] == '[') {
        const char *close = memchr(auth, ']', alen);
        if (close == NULL)
            return URL_BAD;
        host_len = (size_t)(close - auth) - 1;
        const char *after = close + 1;
        if (after < rest) {
            if (*after != ':')
                return URL_BAD;
            port_text = after + 1;
        }
        auth++;
    } else {
        const char *colon = memchr(auth, ':', alen);
        host_len = colon != NULL ? (size_t)(colon - auth) : alen;
        if (colon != NULL)
            port_text = colon + 1;
    }
    if (host_len == 0 || host_len >= sizeof u->host)
        return URL_BAD;
    memcpy(u->host, auth, host_len);
    u->port = url_default_port(u);
    if (port_text != NULL && (u->port = parse_port(port_text, (size_t)(rest - port_text))) < 0)
        return URL_BAD;

    size_t tlen = strcspn(rest, "#");
    if (rest[0] == '#' || rest[0] == '\0')
        tlen = 0;
    int slash = rest[0] != '?';     // path empty: "/" is added
    if (tlen + (slash ? 0 : 1) >= sizeof u->target)
        return URL_BAD;
    if (tlen == 0) {
        strcpy(u->target, "/");
    } else {
        size_t o = 0;
        if (!slash)
            u->target[o++] = '/';
        memcpy(u->target + o, rest, tlen);
    }
    return URL_OK;
}

// Removes "." and ".." segments from path (starts with '/'), in place.
static void remove_dots(char *path)
{
    char out[URL_TARGET_MAX + 1];
    size_t o = 0;
    const char *p = path;
    while (*p == '/') {
        p++;
        const char *e = strchr(p, '/');
        size_t len = e != NULL ? (size_t)(e - p) : strlen(p);
        int last = e == NULL;
        if (len == 1 && p[0] == '.') {
            if (last)
                out[o++] = '/';
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            while (o > 0 && out[o - 1] != '/')
                o--;
            if (o > 0)
                o--;
            if (last)
                out[o++] = '/';
        } else {
            out[o++] = '/';
            memcpy(out + o, p, len);
            o += len;
        }
        p += len;
    }
    if (o == 0)
        out[o++] = '/';
    memcpy(path, out, o);
    path[o] = '\0';
}

int url_resolve(const url_t *base, const char *location, url_t *out)
{
    if (has_bad_chars(location))
        return URL_BAD;
    if (scheme_len(location) > 0)
        return url_parse(location, out);
    if (location[0] == '/' && location[1] == '/') {
        char full[URL_HOST_MAX + URL_TARGET_MAX + 16];
        if (snprintf(full, sizeof full, "%s:%s", base->scheme, location) >= (int)sizeof full)
            return URL_BAD;
        return url_parse(full, out);
    }

    char loc[URL_TARGET_MAX + 1];
    size_t ll = strcspn(location, "#");
    if (ll >= sizeof loc)
        return URL_BAD;
    memcpy(loc, location, ll);
    loc[ll] = '\0';

    const char *q = strchr(base->target, '?');
    size_t base_path = q != NULL ? (size_t)(q - base->target) : strlen(base->target);
    char merged[URL_TARGET_MAX + 1];
    int n;
    if (loc[0] == '\0') {
        n = snprintf(merged, sizeof merged, "%s", base->target);
    } else if (loc[0] == '?') {
        n = snprintf(merged, sizeof merged, "%.*s%s", (int)base_path, base->target, loc);
    } else if (loc[0] == '/') {
        n = snprintf(merged, sizeof merged, "%s", loc);
    } else {
        const char *slash = last_slash(base->target, base_path);
        size_t dir = slash != NULL ? (size_t)(slash - base->target) + 1 : 1;
        n = snprintf(merged, sizeof merged, "%.*s%s", (int)dir, base->target, loc);
    }
    if (n < 0 || n >= (int)sizeof merged)
        return URL_BAD;

    char *query = strchr(merged, '?');
    char saved[URL_TARGET_MAX + 1] = "";
    if (query != NULL) {
        snprintf(saved, sizeof saved, "%s", query);
        *query = '\0';
    }
    remove_dots(merged);
    if (strlen(merged) + strlen(saved) >= sizeof out->target)
        return URL_BAD;

    *out = *base;
    strcpy(out->target, merged);
    strcat(out->target, saved);
    return URL_OK;
}

int url_filename(const url_t *u, char *out, size_t size)
{
    size_t plen = strcspn(u->target, "?");
    const char *slash = last_slash(u->target, plen);
    const char *name = slash != NULL ? slash + 1 : u->target;
    size_t n = plen - (size_t)(name - u->target);
    if (n == 0 || n >= size || (n == 1 && name[0] == '.') || (n == 2 && name[0] == '.' && name[1] == '.'))
        return -1;
    memcpy(out, name, n);
    out[n] = '\0';
    return 0;
}

int url_host_header(const url_t *u, char *out, size_t size)
{
    int v6 = strchr(u->host, ':') != NULL;
    int n;
    if (u->port == url_default_port(u))
        n = snprintf(out, size, v6 ? "[%s]" : "%s", u->host);
    else
        n = snprintf(out, size, v6 ? "[%s]:%d" : "%s:%d", u->host, u->port);
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

int url_format(const url_t *u, char *out, size_t size)
{
    char host[URL_HOST_MAX + 16];
    if (url_host_header(u, host, sizeof host) != 0)
        return -1;
    int n = snprintf(out, size, "%s://%s%s", u->scheme, host, u->target);
    return n >= 0 && (size_t)n < size ? 0 : -1;
}
