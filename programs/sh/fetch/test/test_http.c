// Host test for http.c: every response is fed whole and one byte at a time.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "http.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

typedef struct {
    char body[200000];
    size_t body_len;
    char lines[4096];       // status/header lines, '|' separated
    int headers_calls;
    int headers_rc;         // what headers_done returns
    int body_rc;
    int status_at_headers;
} rec_t;

static void on_line(void *ctx, const http_resp_t *r, const char *line, size_t len)
{
    rec_t *c = ctx;
    (void)r;
    strncat(c->lines, line, len);
    strcat(c->lines, "|");
}

static int on_headers(void *ctx, const http_resp_t *r)
{
    rec_t *c = ctx;
    c->headers_calls++;
    c->status_at_headers = r->status;
    return c->headers_rc;
}

static int on_body(void *ctx, const char *buf, size_t n)
{
    rec_t *c = ctx;
    memcpy(c->body + c->body_len, buf, n);
    c->body_len += n;
    c->body[c->body_len] = '\0';
    return c->body_rc;
}

static const http_cb_t cb = { on_line, on_headers, on_body };

static http_resp_t resp;

// Feeds text (all at once, or by byte), then eof if it was not done. Returns
// the final state.
static int run(rec_t *rec, const char *text, size_t len, int by_byte, int is_head)
{
    memset(rec, 0, sizeof *rec);
    http_resp_init(&resp, &cb, rec, is_head);
    int rc = HTTP_MORE;
    if (by_byte) {
        for (size_t i = 0; i < len && rc == HTTP_MORE; i++)
            rc = http_resp_feed(&resp, text + i, 1);
    } else {
        rc = http_resp_feed(&resp, text, len);
    }
    if (rc == HTTP_MORE)
        rc = http_resp_eof(&resp);
    return rc;
}

// Both ways must give rc and body.
static int both(const char *text, int is_head, int want_rc, const char *want_body)
{
    static rec_t rec;
    int ok = 1;
    for (int by_byte = 0; by_byte < 2; by_byte++) {
        int rc = run(&rec, text, strlen(text), by_byte, is_head);
        if (rc != want_rc || (want_body != NULL && strcmp(rec.body, want_body) != 0)) {
            printf("  %s: rc %d (want %d) body [%s]\n", by_byte ? "by byte" : "whole", rc, want_rc, rec.body);
            ok = 0;
        }
    }
    return ok;
}

int main(void)
{
    static rec_t rec;

    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 0, HTTP_DONE, "hello"));
    CHECK(run(&rec, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-A:  v \r\n\r\nhelloEXTRA", strlen("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-A:  v \r\n\r\nhelloEXTRA"), 0, 0) == HTTP_DONE);
    CHECK(strcmp(rec.body, "hello") == 0 && resp.status == 200 && strcmp(resp.reason, "OK") == 0 &&
          resp.content_length == 5);
    CHECK(strcmp(rec.lines, "HTTP/1.1 200 OK|Content-Length: 5|X-A:  v |") == 0);
    CHECK(both("HTTP/1.0 200 OK\r\nContent-Length: 0\r\n\r\n", 0, HTTP_DONE, ""));
    CHECK(both("HTTP/1.1 200 OK\r\ncontent-LENGTH: 3\r\n\r\nabc", 0, HTTP_DONE, "abc"));
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: 3\r\nContent-Length: 3\r\n\r\nabc", 0, HTTP_DONE, "abc"));
    CHECK(both("HTTP/1.1 200\r\nContent-Length: 1\r\n\r\nx", 0, HTTP_DONE, "x"));
    CHECK(run(&rec, "HTTP/1.1 404 Not Found\r\nLocation: /x\r\nContent-Length: 0\r\n\r\n", strlen("HTTP/1.1 404 Not Found\r\nLocation: /x\r\nContent-Length: 0\r\n\r\n"), 0, 0) == HTTP_DONE);
    CHECK(resp.status == 404 && strcmp(resp.reason, "Not Found") == 0 && strcmp(resp.location, "/x") == 0);

    // bare LF
    CHECK(both("HTTP/1.1 200 OK\nContent-Length: 2\n\nhi", 0, HTTP_DONE, "hi"));

    // chunked
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n", 0,
               HTTP_DONE, "hello world"));
    CHECK(both("HTTP/1.1 200 OK\r\ntransfer-encoding: Chunked\r\n\r\nA\r\n0123456789\r\na\r\nabcdefghij\r\n0\r\n\r\n", 0,
               HTTP_DONE, "0123456789abcdefghij"));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n3;ext=1;x\r\nabc\r\n0;last\r\n\r\n", 0,
               HTTP_DONE, "abc"));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", 0, HTTP_DONE, ""));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhi\r\n0\r\nX-Trailer: 1\r\nY: 2\r\n\r\n", 0,
               HTTP_DONE, "hi"));
    CHECK(both("HTTP/1.1 200 OK\nTransfer-Encoding: chunked\nContent-Length: 99\n\n2\nhi\n0\n\n", 0, HTTP_DONE, "hi"));
    // trailers are not shown as lines
    run(&rec, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nT: 1\r\n\r\n", strlen("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nT: 1\r\n\r\n"), 0, 0);
    CHECK(strstr(rec.lines, "T: 1") == NULL);

    // until close
    CHECK(both("HTTP/1.1 200 OK\r\n\r\nraw bytes", 0, HTTP_DONE, "raw bytes"));
    CHECK(both("HTTP/1.1 200 OK\r\n\r\n", 0, HTTP_DONE, ""));
    {
        // fed in two reads, then eof
        memset(&rec, 0, sizeof rec);
        http_resp_init(&resp, &cb, &rec, 0);
        CHECK(http_resp_feed(&resp, "HTTP/1.1 200 OK\r\n\r\nab", 21) == HTTP_MORE);
        CHECK(http_resp_feed(&resp, "cd", 2) == HTTP_MORE);
        CHECK(http_resp_eof(&resp) == HTTP_DONE && strcmp(rec.body, "abcd") == 0 && resp.body_bytes == 4);
    }

    // no body
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n", 1, HTTP_DONE, ""));
    CHECK(both("HTTP/1.1 204 No Content\r\nContent-Length: 5\r\n\r\n", 0, HTTP_DONE, ""));
    CHECK(both("HTTP/1.1 304 Not Modified\r\nContent-Length: 5\r\n\r\nabcde", 0, HTTP_DONE, ""));
    CHECK(both("HTTP/1.1 204 No Content\r\n\r\n", 0, HTTP_DONE, ""));

    // interim responses
    CHECK(both("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok", 0, HTTP_DONE, "ok"));
    run(&rec, "HTTP/1.1 100 Continue\r\nX: 1\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok", strlen("HTTP/1.1 100 Continue\r\nX: 1\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok"), 0, 0);
    CHECK(rec.headers_calls == 1 && rec.status_at_headers == 200 && resp.content_length == 2);

    // callbacks steer
    memset(&rec, 0, sizeof rec);
    rec.headers_rc = 1;
    http_resp_init(&resp, &cb, &rec, 0);
    CHECK(http_resp_feed(&resp, "HTTP/1.1 302 Found\r\nLocation: /b\r\nContent-Length: 3\r\n\r\nabc", 56) == HTTP_DONE);
    CHECK(rec.body_len == 0 && strcmp(resp.location, "/b") == 0);
    memset(&rec, 0, sizeof rec);
    rec.headers_rc = -1;
    http_resp_init(&resp, &cb, &rec, 0);
    CHECK(http_resp_feed(&resp, "HTTP/1.1 200 OK\r\n\r\n", 19) == HTTP_ERROR && resp.error == HTTP_E_ABORTED);
    memset(&rec, 0, sizeof rec);
    rec.body_rc = -1;
    http_resp_init(&resp, &cb, &rec, 0);
    CHECK(http_resp_feed(&resp, "HTTP/1.1 200 OK\r\n\r\nxyz", 22) == HTTP_ERROR && resp.error == HTTP_E_ABORTED);

    // truncation
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc", 0, HTTP_ERROR, "abc"));
    CHECK(resp.error == HTTP_E_TRUNCATED && strcmp(resp.error_msg, "connection closed early (got 3 of 10 bytes)") == 0);
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhel", 0, HTTP_ERROR, "hel"));
    CHECK(resp.error == HTTP_E_TRUNCATED && strstr(resp.error_msg, "chunked") != NULL);
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n", 0, HTTP_ERROR, "hello"));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n", 0, HTTP_ERROR, ""));

    // bad responses
    CHECK(both("", 0, HTTP_ERROR, NULL) && resp.error == HTTP_E_BAD);
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Le", 0, HTTP_ERROR, NULL) && resp.error == HTTP_E_BAD);
    CHECK(both("garbage\r\n\r\n", 0, HTTP_ERROR, NULL) && resp.error == HTTP_E_BAD);
    CHECK(both("HTTP/2 200 OK\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 20 OK\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 2000 OK\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nFolded: a\r\n b\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nno colon\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\nabc", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: x\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", 0, HTTP_ERROR, NULL));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhiXX", 0, HTTP_ERROR, "hi"));
    CHECK(both("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFF\r\n", 0, HTTP_ERROR, NULL));

    {
        // a line of 8 KB or more
        static char big[HTTP_LINE_MAX + 100];
        strcpy(big, "HTTP/1.1 200 OK\r\nX: ");
        size_t n = strlen(big);
        memset(big + n, 'a', HTTP_LINE_MAX);
        strcpy(big + n + HTTP_LINE_MAX, "\r\n\r\n");
        CHECK(both(big, 0, HTTP_ERROR, NULL));
        // just under the limit is fine
        big[n + HTTP_LINE_MAX - 100] = '\0';
        strcat(big, "\r\n\r\n");
        CHECK(both(big, 0, HTTP_DONE, ""));
    }
    {
        // 100 headers pass, 101 do not
        static char many[8000];
        for (int count = 100; count <= 101; count++) {
            strcpy(many, "HTTP/1.1 200 OK\r\n");
            for (int i = 0; i < count; i++)
                strcat(many, "H: v\r\n");
            strcat(many, "\r\n");
            CHECK(both(many, 0, count == 100 ? HTTP_DONE : HTTP_ERROR, NULL));
        }
    }
    {
        // a large body fed in odd pieces
        static char text[70000];
        size_t n = (size_t)sprintf(text, "HTTP/1.1 200 OK\r\nContent-Length: 65536\r\n\r\n");
        for (int i = 0; i < 65536; i++)
            text[n + (size_t)i] = (char)('a' + i % 26);
        memset(&rec, 0, sizeof rec);
        http_resp_init(&resp, &cb, &rec, 0);
        size_t i = 0, step = 1;
        int rc = HTTP_MORE;
        while (i < n + 65536 && rc == HTTP_MORE) {
            size_t m = n + 65536 - i < step ? n + 65536 - i : step;
            rc = http_resp_feed(&resp, text + i, m);
            i += m;
            step = step * 3 % 2000 + 1;
        }
        CHECK(rc == HTTP_DONE && rec.body_len == 65536 && memcmp(rec.body, text + n, 65536) == 0);
    }

    // requests
    {
        char out[1024];
        url_t u;
        url_parse("http://example.com/a?b=1", &u);
        int n = http_request_build(out, sizeof out, "GET", &u, -1, NULL, NULL, 0);
        CHECK(n > 0 && (size_t)n == strlen(out));
        CHECK(strcmp(out, "GET /a?b=1 HTTP/1.1\r\nHost: example.com\r\nUser-Agent: fetch/1.0 (Ace of Clubs)\r\n"
                          "Accept: */*\r\nConnection: close\r\n\r\n") == 0);
        url_parse("http://h:8080", &u);
        http_request_build(out, sizeof out, "HEAD", &u, -1, NULL, NULL, 0);
        CHECK(strncmp(out, "HEAD / HTTP/1.1\r\nHost: h:8080\r\n", 31) == 0);
        url_parse("http://[::1]/", &u);
        http_request_build(out, sizeof out, "GET", &u, -1, NULL, NULL, 0);
        CHECK(strstr(out, "Host: [::1]\r\n") != NULL);
        url_parse("http://[::1]:81/", &u);
        http_request_build(out, sizeof out, "GET", &u, -1, NULL, NULL, 0);
        CHECK(strstr(out, "Host: [::1]:81\r\n") != NULL);

        url_parse("h/p", &u);
        http_request_build(out, sizeof out, "POST", &u, 7, "application/x-www-form-urlencoded", NULL, 0);
        CHECK(strstr(out, "POST /p HTTP/1.1\r\n") == out && strstr(out, "Content-Length: 7\r\n") != NULL &&
              strstr(out, "Content-Type: application/x-www-form-urlencoded\r\n") != NULL);
        http_request_build(out, sizeof out, "PUT", &u, 0, NULL, NULL, 0);
        CHECK(strstr(out, "Content-Length: 0\r\n") != NULL && strstr(out, "Content-Type") == NULL);

        const char *hs[] = { "X-Test: 1", "user-agent: t", "Accept:", "content-type: text/plain" };
        http_request_build(out, sizeof out, "POST", &u, 3, "application/x-www-form-urlencoded", hs, 4);
        CHECK(strstr(out, "X-Test: 1\r\n") != NULL);
        CHECK(strstr(out, "user-agent: t\r\n") != NULL && strstr(out, "fetch/1.0") == NULL);
        CHECK(strstr(out, "Accept") == NULL);
        CHECK(strstr(out, "content-type: text/plain\r\n") != NULL && strstr(out, "urlencoded") == NULL);
        CHECK(strstr(out, "Connection: close\r\n") != NULL);
        CHECK(strcmp(out + strlen(out) - 4, "\r\n\r\n") == 0);
        const char *host[] = { "Host: other" };
        http_request_build(out, sizeof out, "GET", &u, -1, NULL, host, 1);
        CHECK(strstr(out, "Host: other\r\n") != NULL && strstr(out, "Host: h\r\n") == NULL);

        CHECK(http_request_build(out, 20, "GET", &u, -1, NULL, NULL, 0) == -1);
        CHECK(http_request_build(out, 90, "GET", &u, -1, NULL, NULL, 0) == -1);   // the blank line does not fit
    }

    printf("test_http: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
