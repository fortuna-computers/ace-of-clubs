// gopher: URL parsing and formatting.
#include "gopher_url.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Percent-decode s into out (size bytes). The decoded text is split at the
// first tab: before it in out, after it in query (*has_query set). -1: too
// long or a bad escape.
static int decode(const char *s, char *out, size_t size, char *query, size_t qsize, int *has_query)
{
    char *dst = out;
    size_t cap = size;
    *has_query = 0;
    for (; *s != '\0'; s++) {
        char c = *s;
        if (c == '%') {
            int h = hex_value(s[1]), l = h < 0 ? -1 : hex_value(s[2]);
            if (l < 0)
                return -1;
            c = (char)(h * 16 + l);
            s += 2;
        }
        if (c == '\t' && !*has_query) {
            *dst = '\0';
            *has_query = 1;
            dst = query;
            cap = qsize;
            continue;
        }
        if (cap < 2)
            return -1;
        *dst++ = c;
        cap--;
    }
    *dst = '\0';
    return 0;
}

int gopher_url_parse(const char *text, gopher_url_t *u, const char **err)
{
    static const char scheme[] = "gopher://";
    const char *s = text;
    memset(u, 0, sizeof *u);
    if (strncasecmp(s, scheme, sizeof scheme - 1) == 0)
        s += sizeof scheme - 1;
    else if (strstr(s, "://") != NULL && strstr(s, "://") < s + strcspn(s, "/")) {
        *err = "not a gopher URL";
        return -1;
    }
    // host, [ipv6] allowed
    const char *host = s, *host_end;
    if (*s == '[') {
        host = s + 1;
        host_end = strchr(s, ']');
        if (host_end == NULL) {
            *err = "no host";
            return -1;
        }
        s = host_end + 1;
    } else {
        host_end = s + strcspn(s, ":/");
        s = host_end;
    }
    if (host_end == host) {
        *err = "no host";
        return -1;
    }
    if ((size_t)(host_end - host) > GOPHER_HOST_MAX) {
        *err = "too long";
        return -1;
    }
    memcpy(u->host, host, (size_t)(host_end - host));
    u->port = 70;
    if (*s == ':') {
        char *end;
        long v = strtol(s + 1, &end, 10);
        if (end == s + 1 || (*end != '\0' && *end != '/') || v < 1 || v > 65535) {
            *err = "bad port";
            return -1;
        }
        u->port = (int)v;
        s = end;
    }
    if (*s != '\0' && *s != '/') {
        *err = "bad port";
        return -1;
    }
    // path: /Tselector
    if (*s == '\0' || s[1] == '\0') {
        u->type = '1';
        return 0;
    }
    u->type = s[1];
    if (decode(s + 2, u->selector, sizeof u->selector, u->query, sizeof u->query, &u->has_query) != 0) {
        *err = "too long";
        return -1;
    }
    return 0;
}

// Appends text to buf at *len (size bytes), encoding what a URL cannot hold.
static void put_encoded(char *buf, size_t size, size_t *len, const char *text)
{
    for (; *text != '\0'; text++) {
        unsigned char c = (unsigned char)*text;
        char piece[4];
        int n;
        if (c <= ' ' || c == 0x7f || c == '%' || c == '<' || c == '>')
            n = snprintf(piece, sizeof piece, "%%%02X", c);
        else
            n = snprintf(piece, sizeof piece, "%c", c);
        for (int i = 0; i < n; i++)
            if (*len + 1 < size)
                buf[(*len)++] = piece[i];
    }
}

size_t gopher_url_format(const gopher_url_t *u, char *buf, size_t size)
{
    size_t len = 0;
    if (size == 0)
        return 0;
    const char *head = "gopher://";
    for (; *head != '\0' && len + 1 < size; head++)
        buf[len++] = *head;
    int v6 = strchr(u->host, ':') != NULL;
    if (v6 && len + 1 < size)
        buf[len++] = '[';
    for (const char *h = u->host; *h != '\0' && len + 1 < size; h++)
        buf[len++] = *h;
    if (v6 && len + 1 < size)
        buf[len++] = ']';
    if (u->port != 70) {
        char port[8];
        snprintf(port, sizeof port, ":%d", u->port);
        put_encoded(buf, size, &len, port);
    }
    if (len + 1 < size)
        buf[len++] = '/';
    if (!(u->type == '1' && u->selector[0] == '\0' && !u->has_query)) {
        if (len + 1 < size)
            buf[len++] = u->type;
        put_encoded(buf, size, &len, u->selector);
        if (u->has_query) {
            put_encoded(buf, size, &len, "\t");
            put_encoded(buf, size, &len, u->query);
        }
    }
    buf[len] = '\0';
    return len;
}
