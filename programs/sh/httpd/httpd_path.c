// httpd's paths (task 8.6b2); see httpd_path.h. Host-tested.
#include "httpd_path.h"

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

// The segment that ends at out[len] (exclusive): "." or ".." is refused.
static int dot_segment(const char *out, size_t len)
{
    size_t start = len;
    while (start > 0 && out[start - 1] != '/')
        start--;
    size_t seg = len - start;
    return (seg == 1 && out[start] == '.') || (seg == 2 && out[start] == '.' && out[start + 1] == '.');
}

const char *httpd_path_check(const char *raw, size_t n, char *out)
{
    if (n == 0 || raw[0] != '/')
        return "the path does not start with /";
    size_t len = 0;
    for (size_t i = 0; i < n; i++) {
        char c = raw[i];
        if (c == '%') {
            int hi = i + 2 < n ? hex_value(raw[i + 1]) : -1;
            int lo = i + 2 < n ? hex_value(raw[i + 2]) : -1;
            if (hi < 0 || lo < 0)
                return "bad %-escape in the path";
            c = (char)(hi * 16 + lo);
            i += 2;
            if (c == '\0')
                return "%00 in the path";
            if (c == '/')
                return "%2F in the path";
        } else if (c == '/') {
            if (dot_segment(out, len))
                return "a . or .. segment in the path";
            if (len > 0 && out[len - 1] == '/')
                continue;   // "//" is "/"
        }
        if (len + 1 >= HTTPD_PATH_MAX)
            return "the path is too long";
        out[len++] = c;
    }
    if (dot_segment(out, len))
        return "a . or .. segment in the path";
    out[len] = '\0';
    return NULL;
}

const char *httpd_dest_path(const char *value, char *out, size_t size)
{
    if (size < HTTPD_PATH_MAX)
        return "no room for the destination";
    const char *p = value;
    if (strncasecmp(p, "http://", 7) == 0 || strncasecmp(p, "https://", 8) == 0) {
        p = strstr(p, "//") + 2;
        p += strcspn(p, "/?#");   // skip host[:port]
        if (*p != '/')
            return "no path in the destination";
    } else if (*p != '/') {
        return "the destination is not a path or an http:// URL";
    }
    size_t n = strcspn(p, "?#");
    return httpd_path_check(p, n, out);
}

int httpd_path_encode(const char *s, char *out, size_t size)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t len = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                   c == '.' || c == '_' || c == '~' || c == '/';
        size_t need = keep ? 1 : 3;
        if (len + need + 1 > size)
            return -1;
        if (keep) {
            out[len++] = (char)c;
        } else {
            out[len++] = '%';
            out[len++] = hex[c >> 4];
            out[len++] = hex[c & 15];
        }
    }
    if (len + 1 > size)
        return -1;
    out[len] = '\0';
    return (int)len;
}

static const struct {
    const char *ext;
    const char *type;
} mime_types[] = {
    { "html", "text/html; charset=utf-8" },
    { "htm", "text/html; charset=utf-8" },
    { "txt", "text/plain; charset=utf-8" },
    { "md", "text/plain; charset=utf-8" },
    { "c", "text/plain; charset=utf-8" },
    { "h", "text/plain; charset=utf-8" },
    { "lua", "text/plain; charset=utf-8" },
    { "conf", "text/plain; charset=utf-8" },
    { "sh", "text/plain; charset=utf-8" },
    { "css", "text/css" },
    { "js", "text/javascript" },
    { "json", "application/json" },
    { "png", "image/png" },
    { "jpg", "image/jpeg" },
    { "jpeg", "image/jpeg" },
    { "gif", "image/gif" },
    { "bmp", "image/bmp" },
    { "svg", "image/svg+xml" },
    { "pdf", "application/pdf" },
    { "wav", "audio/wav" },
    { "mp3", "audio/mpeg" },
    { "zip", "application/zip" },
    { "gz", "application/gzip" },
    { "tar", "application/x-tar" },
};

const char *httpd_mime(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(slash ? slash : path, '.');
    if (dot != NULL)
        for (size_t i = 0; i < sizeof mime_types / sizeof mime_types[0]; i++)
            if (strcasecmp(dot + 1, mime_types[i].ext) == 0)
                return mime_types[i].type;
    return "application/octet-stream";
}
