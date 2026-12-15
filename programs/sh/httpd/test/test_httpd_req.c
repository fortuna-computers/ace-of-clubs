// Host test for httpd_req.c.
#include <stdio.h>
#include <string.h>

#include "httpd_req.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static httpd_req_t r;
static size_t used;

static int feed_all(const char *s)
{
    httpd_req_init(&r);
    return httpd_req_feed(&r, s, strlen(s), &used);
}

// One byte per feed: MORE until the last byte of the head.
static int feed_bytes(const char *s)
{
    httpd_req_init(&r);
    size_t n = strlen(s);
    for (size_t i = 0; i < n; i++) {
        int st = httpd_req_feed(&r, s + i, 1, &used);
        if (st != HTTPD_REQ_MORE)
            return i == n - 1 ? st : -1;
    }
    return HTTPD_REQ_MORE;
}

int main(void)
{
    // a plain GET, CRLF
    CHECK(feed_all("GET /sd/x.txt HTTP/1.1\r\nHost: b\r\n\r\n") == HTTPD_REQ_DONE);
    CHECK(r.method == HTTPD_GET && strcmp(r.method_name, "GET") == 0);
    CHECK(strcmp(r.path, "/sd/x.txt") == 0);
    CHECK(r.content_length == -1 && !r.chunked && !r.expect_continue);
    CHECK(r.authorization == NULL && r.destination == NULL);

    // byte by byte, bare LF, query dropped, headers in any case
    CHECK(feed_bytes("HEAD /sd/a%20b/?x=1&y=%2F HTTP/1.0\nauthorization:  Basic OnB3 \nX-Other: 1\n\n") ==
          HTTPD_REQ_DONE);
    CHECK(r.method == HTTPD_HEAD);
    CHECK(strcmp(r.path, "/sd/a b/") == 0);
    CHECK(r.authorization != NULL && strcmp(r.authorization, "Basic OnB3") == 0);

    // a fragment is dropped too; leading blank lines are skipped
    CHECK(feed_all("\r\nGET /x#frag HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && strcmp(r.path, "/x") == 0);

    // the body's first bytes after the head
    const char *put = "PUT /sd/f HTTP/1.1\r\nContent-Length: 5\r\nExpect: 100-continue\r\n"
                      "Destination: http://h/sd/g\r\n\r\nhello";
    CHECK(feed_all(put) == HTTPD_REQ_DONE);
    CHECK(r.method == HTTPD_PUT && r.content_length == 5 && r.expect_continue);
    CHECK(strlen(put) - used == 5 && strcmp(put + used, "hello") == 0);
    CHECK(r.destination != NULL && strcmp(r.destination, "http://h/sd/g") == 0);

    // chunked, other methods
    CHECK(feed_all("PUT /f HTTP/1.1\r\nTransfer-Encoding: gzip, Chunked\r\n\r\n") == HTTPD_REQ_DONE && r.chunked);
    CHECK(feed_all("DELETE /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && r.method == HTTPD_DELETE);
    CHECK(feed_all("MKCOL /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && r.method == HTTPD_MKCOL);
    CHECK(feed_all("MOVE /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && r.method == HTTPD_MOVE);
    CHECK(feed_all("OPTIONS /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && r.method == HTTPD_OTHER &&
          strcmp(r.method_name, "OPTIONS") == 0);
    CHECK(feed_all("get /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE && r.method == HTTPD_OTHER);   // case-sensitive
    CHECK(feed_all("AVERYVERYLONGMETHODNAME /f HTTP/1.1\r\n\r\n") == HTTPD_REQ_DONE &&
          strcmp(r.method_name, "AVERYVERYLONGME") == 0);

    // not complete yet
    CHECK(feed_all("GET / HTTP/1.1\r\nHost: b\r\n") == HTTPD_REQ_MORE);
    CHECK(feed_all("GET / HTTP/1.1\r\n\r") == HTTPD_REQ_MORE);

    // Content-Length: the same twice is fine; different values are not
    CHECK(feed_all("PUT /f HTTP/1.1\r\nContent-Length: 3\r\ncontent-length: 3\r\n\r\n") == HTTPD_REQ_DONE);
    CHECK(feed_all("PUT /f HTTP/1.1\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\n") == 400);
    CHECK(feed_all("PUT /f HTTP/1.1\r\nContent-Length: -3\r\n\r\n") == 400);
    CHECK(feed_all("PUT /f HTTP/1.1\r\nContent-Length: 3x\r\n\r\n") == 400);
    CHECK(feed_all("PUT /f HTTP/1.1\r\nContent-Length:\r\n\r\n") == 400);

    // errors
    CHECK(feed_all("GET /f\r\n\r\n") == 400 && r.error != NULL);   // no version
    CHECK(feed_all("GET\r\n\r\n") == 400);
    CHECK(feed_all("GET /f HTTP/2.0\r\n\r\n") == 505);
    CHECK(feed_all("GET /f HTTP/0.9\r\n\r\n") == 505);
    CHECK(feed_all("GET /f FTP/1.0\r\n\r\n") == 400);
    CHECK(feed_all("GET /f HTTP/1.1 x\r\n\r\n") == 400);
    CHECK(feed_all("GET /sd/../sys HTTP/1.1\r\n\r\n") == 400);
    CHECK(feed_all("GET sd HTTP/1.1\r\n\r\n") == 400);
    CHECK(feed_all("GET /f HTTP/1.1\r\nNoColon\r\n\r\n") == 400);
    httpd_req_init(&r);
    CHECK(httpd_req_feed(&r, "GET /\0 HTTP/1.1\r\n\r\n", 20, &used) == 400);

    // head too long: 431 once the buffer is full, also when fed in pieces
    static char big[HTTPD_HEAD_MAX + 100];
    strcpy(big, "GET / HTTP/1.1\r\nX: ");
    memset(big + strlen(big), 'a', HTTPD_HEAD_MAX);
    big[HTTPD_HEAD_MAX + 50] = '\0';
    CHECK(feed_all(big) == 431);
    httpd_req_init(&r);
    int st = HTTPD_REQ_MORE;
    for (size_t i = 0; i < strlen(big) && st == HTTPD_REQ_MORE; i += 100)
        st = httpd_req_feed(&r, big + i, 100, &used);
    CHECK(st == 431);
    // exactly the limit, with the empty line, still fits
    memset(big, 0, sizeof big);
    strcpy(big, "GET / HTTP/1.1\r\nX: ");
    memset(big + strlen(big), 'a', HTTPD_HEAD_MAX - strlen(big) - 4);
    strcat(big, "\r\n\r\n");
    CHECK(strlen(big) == HTTPD_HEAD_MAX && feed_all(big) == HTTPD_REQ_DONE);

    // Basic auth ("pw"): ":pw" = OnB3, "u:pw" = dTpwdw==, "pw:" = cHc6, "u:pX" = dTpwWA==
    CHECK(httpd_basic_ok("Basic OnB3", "pw"));
    CHECK(httpd_basic_ok("basic dTpwdw==", "pw"));
    CHECK(!httpd_basic_ok("Basic dTpwWA==", "pw"));    // wrong
    CHECK(!httpd_basic_ok("Basic cHc6", "pw"));        // the password as user name
    CHECK(!httpd_basic_ok("Basic cHc=", "pw"));        // "pw": no colon
    CHECK(!httpd_basic_ok("Basic OnB3=", "pw"));       // bad length
    CHECK(!httpd_basic_ok("Basic O!B3", "pw"));        // not base64
    CHECK(!httpd_basic_ok("Basic dT=wdw==", "pw"));    // '=' in the middle
    CHECK(!httpd_basic_ok("Basic ", "pw"));
    CHECK(!httpd_basic_ok("Bearer OnB3", "pw"));
    CHECK(!httpd_basic_ok(NULL, "pw"));
    CHECK(httpd_basic_ok("Basic Og==", ""));           // ":" with an empty password matches it only
    CHECK(!httpd_basic_ok("Basic Og==", "pw"));
    // a 65-byte password never matches a 64-byte one
    char pw64[65], hdr[200];
    memset(pw64, 'a', 64);
    pw64[64] = '\0';
    // ":" + 65 'a' = 66 bytes -> 88 base64 chars; built from "OmFh" (":aa") + "YWFh" ("aaa") * 21
    strcpy(hdr, "Basic OmFh");
    for (int i = 0; i < 21; i++)
        strcat(hdr, "YWFh");
    CHECK(!httpd_basic_ok(hdr, pw64));
    pw64[63] = '\0';
    CHECK(!httpd_basic_ok(hdr, pw64));

    printf("test_httpd_req: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
