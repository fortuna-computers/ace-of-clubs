// The public IP lookup's rules (wm_pubip_parse.h).
#include "wm_pubip_parse.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

bool pubip_url_parse(const char *s, pubip_url *u)
{
    static const char scheme[] = "http://";
    if (!s || strncmp(s, scheme, sizeof scheme - 1) != 0)
        return false;
    s += sizeof scheme - 1;
    size_t hlen = strcspn(s, ":/");
    if (hlen == 0 || hlen >= PUBIP_HOST_MAX)
        return false;
    memcpy(u->host, s, hlen);
    u->host[hlen] = '\0';
    s += hlen;
    u->port = 80;
    if (*s == ':') {
        s++;
        int port = 0, digits = 0;
        for (; isdigit((unsigned char)*s); s++, digits++) {
            port = port * 10 + (*s - '0');
            if (port > 65535)
                return false;
        }
        if (digits == 0 || port == 0)
            return false;
        u->port = port;
    }
    if (*s == '\0')
        s = "/";
    if (*s != '/' || strlen(s) >= PUBIP_PATH_MAX)
        return false;
    strcpy(u->path, s);
    return true;
}

bool pubip_request(const pubip_url *u, char *out, size_t size)
{
    int n = snprintf(out, size, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ace-wm\r\n\r\n",
                     u->path, u->host);
    return n > 0 && (size_t)n < size;
}

// A dotted quad: four numbers 0-255 of 1-3 digits, nothing else.
static bool dotted_quad(const char *s, size_t n)
{
    int parts = 0, digits = 0, value = 0;
    for (size_t i = 0; i <= n; i++) {
        char c = i < n ? s[i] : '.';
        if (isdigit((unsigned char)c)) {
            value = value * 10 + (c - '0');
            if (++digits > 3 || value > 255)
                return false;
        } else if (c == '.' && digits > 0) {
            parts++;
            digits = value = 0;
        } else {
            return false;
        }
    }
    return parts == 4;
}

bool pubip_response(const char *resp, size_t len, char out[16])
{
    if (len < 12 || strncmp(resp, "HTTP/1.", 7) != 0 || resp[8] != ' ' ||
        strncmp(resp + 9, "200", 3) != 0)
        return false;
    // The body starts after the blank line (CRLF CRLF, or LF LF).
    const char *body = NULL;
    for (size_t i = 0; i + 1 < len && !body; i++) {
        if (resp[i] == '\n' && resp[i + 1] == '\n')
            body = resp + i + 2;
        else if (resp[i] == '\n' && i + 2 < len && resp[i + 1] == '\r' && resp[i + 2] == '\n')
            body = resp + i + 3;
    }
    if (!body)
        return false;
    const char *end = resp + len;
    while (body < end && isspace((unsigned char)*body))
        body++;
    while (end > body && isspace((unsigned char)end[-1]))
        end--;
    size_t n = (size_t)(end - body);
    if (n < 7 || n > 15 || !dotted_quad(body, n))
        return false;
    memcpy(out, body, n);
    out[n] = '\0';
    return true;
}
