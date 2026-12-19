#include "http.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// --- request

#define USER_AGENT "fetch/1.0 (Ace of Clubs)"

typedef struct {
    char *out;
    size_t size, len;
    int overflow;
} sink_t;

static void put(sink_t *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void put(sink_t *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(s->out + s->len, s->size - s->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= s->size - s->len)
        s->overflow = 1;
    else
        s->len += (size_t)n;
}

// Is the "Name: value" header h about the header called name?
static int header_is(const char *h, const char *name)
{
    size_t n = strlen(name);
    return strncasecmp(h, name, n) == 0 && h[n] == ':';
}

static int overridden(const char *const *headers, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (header_is(headers[i], name))
            return 1;
    return 0;
}

// The value of "Name:   value" is empty (the header is to be removed).
static int value_empty(const char *h)
{
    h = strchr(h, ':') + 1;
    while (*h == ' ' || *h == '\t')
        h++;
    return *h == '\0';
}

int http_request_build(char *out, size_t size, const char *method, const url_t *u,
                       long long body_len, const char *content_type,
                       const char *const *headers, int nheaders)
{
    char host[URL_HOST_MAX + 16];
    if (url_host_header(u, host, sizeof host) != 0)
        return -1;
    sink_t s = { out, size, 0, 0 };
    put(&s, "%s %s HTTP/1.1\r\n", method, u->target);
    if (!overridden(headers, nheaders, "Host"))
        put(&s, "Host: %s\r\n", host);
    if (!overridden(headers, nheaders, "User-Agent"))
        put(&s, "User-Agent: %s\r\n", USER_AGENT);
    if (!overridden(headers, nheaders, "Accept"))
        put(&s, "Accept: */*\r\n");
    if (!overridden(headers, nheaders, "Connection"))
        put(&s, "Connection: close\r\n");
    if (body_len >= 0 && !overridden(headers, nheaders, "Content-Length"))
        put(&s, "Content-Length: %lld\r\n", body_len);
    if (content_type != NULL && !overridden(headers, nheaders, "Content-Type"))
        put(&s, "Content-Type: %s\r\n", content_type);
    for (int i = 0; i < nheaders; i++)
        if (!value_empty(headers[i]))
            put(&s, "%s\r\n", headers[i]);
    put(&s, "\r\n");
    return s.overflow ? -1 : (int)s.len;
}

// --- response

enum {
    ST_STATUS,
    ST_HEADERS,
    ST_BODY_LENGTH,
    ST_CHUNK_SIZE,
    ST_CHUNK_DATA,
    ST_CHUNK_END,       // the CR LF after a chunk's data
    ST_TRAILERS,
    ST_BODY_CLOSE,
    ST_DONE,
    ST_ERROR,
};

void http_resp_init(http_resp_t *r, const http_cb_t *cb, void *ctx, int is_head)
{
    memset(r, 0, sizeof *r);
    r->cb = *cb;
    r->ctx = ctx;
    r->is_head = is_head;
    r->content_length = -1;
    r->state = ST_STATUS;
}

static int fail(http_resp_t *r, int kind, const char *msg)
{
    r->state = ST_ERROR;
    r->error = kind;
    snprintf(r->error_msg, sizeof r->error_msg, "%s", msg);
    return HTTP_ERROR;
}

static int bad(http_resp_t *r, const char *msg)
{
    return fail(r, HTTP_E_BAD, msg);
}

// "HTTP/1.x NNN reason"
static int parse_status(http_resp_t *r, const char *l, size_t len)
{
    if (len < 12 || strncmp(l, "HTTP/1.", 7) != 0 || !isdigit((unsigned char)l[7]) || l[8] != ' ' ||
        !isdigit((unsigned char)l[9]) || !isdigit((unsigned char)l[10]) || !isdigit((unsigned char)l[11]) ||
        (len > 12 && l[12] != ' '))
        return bad(r, "bad status line");
    r->status = (l[9] - '0') * 100 + (l[10] - '0') * 10 + (l[11] - '0');
    size_t rl = len > 13 ? len - 13 : 0;
    if (rl >= sizeof r->reason)
        rl = sizeof r->reason - 1;
    memcpy(r->reason, l + 13, rl);
    r->reason[rl] = '\0';
    r->content_length = -1;
    r->chunked = 0;
    r->saw_length = 0;
    r->location[0] = '\0';
    r->nheaders = 0;
    return HTTP_MORE;
}

// Value of a header with leading and trailing blanks left out (not terminated).
static char *trim_value(char *v, size_t *len)
{
    while (*len > 0 && (*v == ' ' || *v == '\t')) {
        v++;
        (*len)--;
    }
    while (*len > 0 && (v[*len - 1] == ' ' || v[*len - 1] == '\t'))
        (*len)--;
    return v;
}

static int ends_with_chunked(const char *v, size_t len)
{
    return len >= 7 && strncasecmp(v + len - 7, "chunked", 7) == 0;
}

static int parse_header(http_resp_t *r, char *l, size_t len)
{
    if (l[0] == ' ' || l[0] == '\t')
        return bad(r, "folded header");
    char *colon = memchr(l, ':', len);
    if (colon == NULL || colon == l)
        return bad(r, "bad header line");
    if (++r->nheaders > HTTP_HEADERS_MAX)
        return bad(r, "too many headers");
    size_t nlen = (size_t)(colon - l);
    size_t vlen = len - nlen - 1;
    char *v = trim_value(colon + 1, &vlen);
    if (nlen == 14 && strncasecmp(l, "Content-Length", 14) == 0) {
        long long n = 0;
        if (vlen == 0 || vlen > 15)
            return bad(r, "bad Content-Length");
        for (size_t i = 0; i < vlen; i++) {
            if (!isdigit((unsigned char)v[i]))
                return bad(r, "bad Content-Length");
            n = n * 10 + (v[i] - '0');
        }
        if (r->saw_length && n != r->content_length)
            return bad(r, "conflicting Content-Length");
        r->saw_length = 1;
        r->content_length = n;
    } else if (nlen == 17 && strncasecmp(l, "Transfer-Encoding", 17) == 0) {
        r->chunked = ends_with_chunked(v, vlen);
    } else if (nlen == 8 && strncasecmp(l, "Location", 8) == 0) {
        if (vlen >= sizeof r->location)
            return bad(r, "Location too long");
        memcpy(r->location, v, vlen);
        r->location[vlen] = '\0';
    }
    return HTTP_MORE;
}

// The blank line after the headers of a response.
static int headers_end(http_resp_t *r)
{
    if (r->status < 200) {          // interim: the real response follows
        r->state = ST_STATUS;
        return HTTP_MORE;
    }
    if (r->chunked)
        r->content_length = -1;
    int body = !(r->is_head || r->status == 204 || r->status == 304);
    if (!body)
        r->content_length = -1;
    int rc = r->cb.headers_done != NULL ? r->cb.headers_done(r->ctx, r) : 0;
    if (rc < 0) {
        fail(r, HTTP_E_ABORTED, "aborted");
        return HTTP_ERROR;
    }
    if (rc > 0 || !body) {
        r->state = ST_DONE;
        return HTTP_DONE;
    }
    if (r->chunked) {
        r->state = ST_CHUNK_SIZE;
    } else if (r->saw_length) {
        r->remaining = r->content_length;
        r->state = r->remaining == 0 ? ST_DONE : ST_BODY_LENGTH;
    } else {
        r->state = ST_BODY_CLOSE;
    }
    return r->state == ST_DONE ? HTTP_DONE : HTTP_MORE;
}

// A chunk-size line: hex digits, then optional extensions.
static int chunk_size(http_resp_t *r, const char *l, size_t len)
{
    long long n = 0;
    size_t i = 0;
    for (; i < len && isxdigit((unsigned char)l[i]); i++) {
        n = n * 16 + (isdigit((unsigned char)l[i]) ? l[i] - '0' : (tolower((unsigned char)l[i]) - 'a' + 10));
        if (n > 0x7fffffffLL)
            return bad(r, "chunk too large");
    }
    if (i == 0 || (i < len && l[i] != ';' && l[i] != ' ' && l[i] != '\t'))
        return bad(r, "bad chunk size");
    r->remaining = n;
    r->state = n == 0 ? ST_TRAILERS : ST_CHUNK_DATA;
    return HTTP_MORE;
}

static int line_done(http_resp_t *r)
{
    char *l = r->line;
    size_t len = r->line_len;
    r->line_len = 0;
    if (len > 0 && l[len - 1] == '\r')
        len--;
    l[len] = '\0';
    switch (r->state) {
    case ST_STATUS: {
        int rc = parse_status(r, l, len);
        if (rc != HTTP_MORE)
            return rc;
        if (r->cb.line != NULL)
            r->cb.line(r->ctx, r, l, len);
        r->state = ST_HEADERS;
        return HTTP_MORE;
    }
    case ST_HEADERS: {
        if (len == 0)
            return headers_end(r);
        int rc = parse_header(r, l, len);
        if (rc != HTTP_MORE)
            return rc;
        if (r->cb.line != NULL)
            r->cb.line(r->ctx, r, l, len);
        return HTTP_MORE;
    }
    case ST_CHUNK_SIZE:
        return chunk_size(r, l, len);
    case ST_CHUNK_END:
        if (len != 0)
            return bad(r, "bad chunk end");
        r->state = ST_CHUNK_SIZE;
        return HTTP_MORE;
    case ST_TRAILERS:
        if (len == 0) {
            r->state = ST_DONE;
            return HTTP_DONE;
        }
        if (++r->nheaders > HTTP_HEADERS_MAX)
            return bad(r, "too many headers");
        return HTTP_MORE;
    default:
        return bad(r, "internal error");
    }
}

static int deliver(http_resp_t *r, const char *buf, size_t n)
{
    if (r->cb.body != NULL && r->cb.body(r->ctx, buf, n) < 0)
        return fail(r, HTTP_E_ABORTED, "aborted");
    r->body_bytes += (long long)n;
    return HTTP_MORE;
}

int http_resp_feed(http_resp_t *r, const char *buf, size_t n)
{
    size_t i = 0;
    r->extra = 0;
    while (i < n) {
        if (r->state == ST_DONE) {
            r->extra = n - i;
            return HTTP_DONE;
        }
        if (r->state == ST_ERROR)
            return HTTP_ERROR;
        int rc = HTTP_MORE;
        switch (r->state) {
        case ST_BODY_LENGTH:
        case ST_CHUNK_DATA: {
            size_t m = n - i;
            if ((long long)m > r->remaining)
                m = (size_t)r->remaining;
            rc = deliver(r, buf + i, m);
            i += m;
            r->remaining -= (long long)m;
            if (rc == HTTP_MORE && r->remaining == 0) {
                if (r->state == ST_BODY_LENGTH) {
                    r->state = ST_DONE;
                    rc = HTTP_DONE;
                } else {
                    r->state = ST_CHUNK_END;
                }
            }
            break;
        }
        case ST_BODY_CLOSE:
            rc = deliver(r, buf + i, n - i);
            i = n;
            break;
        default: {      // a line state: one byte at a time
            char c = buf[i++];
            if (c != '\n') {
                if (r->line_len >= HTTP_LINE_MAX)
                    return bad(r, "line too long");
                r->line[r->line_len++] = c;
                break;
            }
            rc = line_done(r);
            break;
        }
        }
        if (rc == HTTP_ERROR)
            return HTTP_ERROR;
        if (rc == HTTP_DONE) {
            r->extra = n - i;
            return HTTP_DONE;
        }
    }
    return r->state == ST_DONE ? HTTP_DONE : HTTP_MORE;
}

int http_resp_eof(http_resp_t *r)
{
    char msg[96];
    switch (r->state) {
    case ST_DONE:
    case ST_BODY_CLOSE:
        r->state = ST_DONE;
        return HTTP_DONE;
    case ST_ERROR:
        return HTTP_ERROR;
    case ST_BODY_LENGTH:
        snprintf(msg, sizeof msg, "connection closed early (got %lld of %lld bytes)", r->body_bytes,
                 r->content_length);
        return fail(r, HTTP_E_TRUNCATED, msg);
    case ST_CHUNK_SIZE:
    case ST_CHUNK_DATA:
    case ST_CHUNK_END:
    case ST_TRAILERS:
        return fail(r, HTTP_E_TRUNCATED, "connection closed early in chunked body");
    default:
        return bad(r, "connection closed before the response");
    }
}
