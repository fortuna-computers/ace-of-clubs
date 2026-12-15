// httpd's request head parser and Basic auth (task 8.6b2); see httpd_req.h. Host-tested.
#include "httpd_req.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "remote.h"

#define BASIC_DECODED_MAX 256   // user:password; longer is refused

void httpd_req_init(httpd_req_t *r)
{
    memset(r, 0, sizeof *r);
    r->content_length = -1;
}

static int fail(httpd_req_t *r, int status, const char *why)
{
    r->error = why;
    return status;
}

static const struct {
    const char *name;
    httpd_method_t method;
} methods[] = {
    { "GET", HTTPD_GET }, { "HEAD", HTTPD_HEAD }, { "PUT", HTTPD_PUT },
    { "DELETE", HTTPD_DELETE }, { "MKCOL", HTTPD_MKCOL }, { "MOVE", HTTPD_MOVE },
};

// "GET /path?q HTTP/1.1" (NUL-terminated, line end removed).
static int parse_request_line(httpd_req_t *r, char *line)
{
    char *sp1 = strchr(line, ' ');
    if (sp1 == NULL || sp1 == line)
        return fail(r, 400, "bad request line");
    size_t mlen = (size_t)(sp1 - line);
    size_t keep = mlen < sizeof r->method_name - 1 ? mlen : sizeof r->method_name - 1;
    memcpy(r->method_name, line, keep);
    r->method_name[keep] = '\0';
    r->method = HTTPD_OTHER;
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++)
        if (strlen(methods[i].name) == mlen && memcmp(methods[i].name, line, mlen) == 0)
            r->method = methods[i].method;

    char *target = sp1 + 1;
    char *sp2 = strchr(target, ' ');
    if (sp2 == NULL)
        return fail(r, 400, "no HTTP version");
    char *version = sp2 + 1;
    if (strncmp(version, "HTTP/", 5) != 0 || strchr(version, ' ') != NULL)
        return fail(r, 400, "bad HTTP version");
    if (strcmp(version, "HTTP/1.0") != 0 && strcmp(version, "HTTP/1.1") != 0)
        return fail(r, 505, "HTTP version not supported");

    size_t tlen = (size_t)(sp2 - target);
    size_t plen = strcspn(target, "?#");
    if (plen > tlen)
        plen = tlen;
    const char *why = httpd_path_check(target, plen, r->path);
    if (why != NULL)
        return fail(r, 400, why);
    return 0;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    return s;
}

static int parse_header(httpd_req_t *r, char *line)
{
    char *colon = strchr(line, ':');
    if (colon == NULL || colon == line)
        return fail(r, 400, "bad header line");
    *colon = '\0';
    const char *name = line;
    char *value = trim(colon + 1);
    if (strcasecmp(name, "Content-Length") == 0) {
        char *end;
        long v = strtol(value, &end, 10);
        if (*value < '0' || *value > '9' || *end != '\0' || v < 0)
            return fail(r, 400, "bad Content-Length");
        if (r->content_length >= 0 && r->content_length != v)
            return fail(r, 400, "two different Content-Length headers");
        r->content_length = v;
    } else if (strcasecmp(name, "Transfer-Encoding") == 0) {
        for (char *p = value; *p; p++)
            if (strncasecmp(p, "chunked", 7) == 0)
                r->chunked = 1;
    } else if (strcasecmp(name, "Expect") == 0) {
        if (strcasecmp(value, "100-continue") == 0)
            r->expect_continue = 1;
    } else if (strcasecmp(name, "Authorization") == 0) {
        r->authorization = value;
    } else if (strcasecmp(name, "Destination") == 0) {
        r->destination = value;
    }
    return 0;
}

// The whole head is in r->head (lines ending in "\n" or "\r\n", the empty line included).
static int parse_head(httpd_req_t *r)
{
    char *p = r->head;
    int first = 1;
    for (;;) {
        char *nl = strchr(p, '\n');
        if (nl == NULL)
            break;
        *nl = '\0';
        if (nl > p && nl[-1] == '\r')
            nl[-1] = '\0';
        if (*p == '\0')
            break;   // the empty line
        int status = first ? parse_request_line(r, p) : parse_header(r, p);
        if (status != 0)
            return status;
        first = 0;
        p = nl + 1;
    }
    return HTTPD_REQ_DONE;
}

int httpd_req_feed(httpd_req_t *r, const char *bytes, size_t n, size_t *used)
{
    for (size_t i = 0; i < n; i++) {
        char c = bytes[i];
        if (r->len == 0 && (c == '\r' || c == '\n'))
            continue;   // blank lines before the request line are allowed
        if (c == '\0')
            return fail(r, 400, "NUL byte in the request head");
        if (r->len >= HTTPD_HEAD_MAX)
            return fail(r, 431, "request head too long");
        r->head[r->len++] = c;
        if (c != '\n')
            continue;
        size_t line_len = r->len - r->line_start;   // with the '\n'
        int empty = line_len == 1 || (line_len == 2 && r->head[r->line_start] == '\r');
        r->line_start = r->len;
        if (empty) {
            r->head[r->len] = '\0';
            *used = i + 1;
            return parse_head(r);
        }
    }
    *used = n;
    return HTTPD_REQ_MORE;
}

// ---- Basic auth ---------------------------------------------------------------

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

// Strict base64 (padded); returns the decoded length or -1.
static int b64_decode(const char *s, char *out, size_t size)
{
    size_t n = strlen(s), len = 0;
    if (n == 0 || n % 4 != 0)
        return -1;
    for (size_t i = 0; i < n; i += 4) {
        int v[4], pad = 0;
        for (int k = 0; k < 4; k++) {
            if (s[i + k] == '=' && i + 4 == n && k >= 2) {
                v[k] = 0;
                pad++;
            } else if (pad > 0 || (v[k] = b64_value(s[i + k])) < 0) {
                return -1;   // a character after '=', or not base64
            }
        }
        unsigned bits = (unsigned)v[0] << 18 | (unsigned)v[1] << 12 | (unsigned)v[2] << 6 | (unsigned)v[3];
        int bytes = 3 - pad;
        if (len + (size_t)bytes > size)
            return -1;
        for (int k = 0; k < bytes; k++)
            out[len++] = (char)(bits >> (16 - 8 * k));
    }
    return (int)len;
}

int httpd_basic_ok(const char *authorization, const char *password)
{
    if (authorization == NULL || strncasecmp(authorization, "Basic ", 6) != 0)
        return 0;
    const char *b64 = authorization + 6;
    while (*b64 == ' ')
        b64++;
    char decoded[BASIC_DECODED_MAX];
    int n = b64_decode(b64, decoded, sizeof decoded);
    if (n < 0)
        return 0;
    char *colon = memchr(decoded, ':', (size_t)n);
    if (colon == NULL)
        return 0;
    size_t plen = (size_t)n - (size_t)(colon + 1 - decoded);
    return remote_secure_equal(colon + 1, plen, password, strlen(password));
}
