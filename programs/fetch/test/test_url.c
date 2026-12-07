// Host test for url.c.
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "url.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int parse(const char *t, const char *host, int port, const char *target)
{
    url_t u;
    const char *scheme = strncasecmp(t, "https:", 6) == 0 ? "https" : "http";
    return url_parse(t, &u) == URL_OK && strcmp(u.host, host) == 0 && u.port == port &&
           strcmp(u.target, target) == 0 && strcmp(u.scheme, scheme) == 0;
}

static int resolve(const char *base, const char *loc, const char *want)
{
    url_t b, o;
    if (url_parse(base, &b) != URL_OK || url_resolve(&b, loc, &o) != URL_OK)
        return 0;
    char text[1200];
    url_format(&o, text, sizeof text);
    if (strcmp(text, want) != 0)
        printf("  got %s, wanted %s\n", text, want);
    return strcmp(text, want) == 0;
}

int main(void)
{
    url_t u;
    CHECK(parse("http://example.com", "example.com", 80, "/"));
    CHECK(parse("example.com", "example.com", 80, "/"));
    CHECK(parse("HTTP://Example.com/x", "Example.com", 80, "/x"));
    CHECK(parse("example.com:8080/a/b?q=1&r=2", "example.com", 8080, "/a/b?q=1&r=2"));
    CHECK(parse("http://127.0.0.1:1/", "127.0.0.1", 1, "/"));
    CHECK(parse("http://h:65535", "h", 65535, "/"));
    CHECK(parse("http://[::1]/", "::1", 80, "/"));
    CHECK(parse("http://[fe80::1]:81/p", "fe80::1", 81, "/p"));
    CHECK(parse("http://h?q=1", "h", 80, "/?q=1"));
    CHECK(parse("http://h/p?q#frag", "h", 80, "/p?q"));
    CHECK(parse("http://h#frag", "h", 80, "/"));
    CHECK(parse("http://h/a/../b//c/", "h", 80, "/a/../b//c/"));      // sent as given
    CHECK(parse("localhost:80", "localhost", 80, "/"));

    CHECK(parse("https://x/", "x", 443, "/"));
    CHECK(parse("HTTPS://x/", "x", 443, "/"));
    CHECK(parse("https://x:8443/p", "x", 8443, "/p"));
    CHECK(parse("https://[::1]/", "::1", 443, "/"));
    CHECK(url_parse("https://x", &u) == URL_OK && strcmp(u.scheme, "https") == 0);
    CHECK(url_parse("httpsx://x/", &u) == URL_SCHEME);
    CHECK(url_parse("ftp://x/", &u) == URL_SCHEME && strcmp(u.scheme, "ftp") == 0);
    CHECK(url_parse("httpx://x/", &u) == URL_SCHEME);
    CHECK(url_parse("http://u:p@h/", &u) == URL_CREDS);
    CHECK(url_parse("u@h", &u) == URL_CREDS);
    CHECK(url_parse("http://h/p@q", &u) == URL_OK);       // '@' past the authority is fine
    CHECK(url_parse("", &u) == URL_BAD);
    CHECK(url_parse("http://", &u) == URL_BAD);
    CHECK(url_parse("http:///x", &u) == URL_BAD);
    CHECK(url_parse("http://:80/", &u) == URL_BAD);
    CHECK(url_parse("h:0", &u) == URL_BAD);
    CHECK(url_parse("h:65536", &u) == URL_BAD);
    CHECK(url_parse("h:", &u) == URL_BAD);
    CHECK(url_parse("h:x", &u) == URL_BAD);
    CHECK(url_parse("h:80x/", &u) == URL_BAD);
    CHECK(url_parse("[::1", &u) == URL_BAD);
    CHECK(url_parse("[::1]x", &u) == URL_BAD);
    CHECK(url_parse("[]/", &u) == URL_BAD);
    CHECK(url_parse("h/a b", &u) == URL_BAD);
    CHECK(url_parse("h/a\r\nb", &u) == URL_BAD);
    char big[2000];
    memset(big, 'a', sizeof big);
    memcpy(big, "h/", 2);
    big[1500] = '\0';
    CHECK(url_parse(big, &u) == URL_BAD);

    // -O names
    char name[64];
    url_parse("h/a/b.txt?x=/y", &u);
    CHECK(url_filename(&u, name, sizeof name) == 0 && strcmp(name, "b.txt") == 0);
    url_parse("h/file", &u);
    CHECK(url_filename(&u, name, sizeof name) == 0 && strcmp(name, "file") == 0);
    url_parse("h/", &u);
    CHECK(url_filename(&u, name, sizeof name) == -1);
    url_parse("h", &u);
    CHECK(url_filename(&u, name, sizeof name) == -1);
    url_parse("h/dir/", &u);
    CHECK(url_filename(&u, name, sizeof name) == -1);
    url_parse("h/dir/?x", &u);
    CHECK(url_filename(&u, name, sizeof name) == -1);
    url_parse("h/..", &u);
    CHECK(url_filename(&u, name, sizeof name) == -1);
    url_parse("h/abcdefgh", &u);
    CHECK(url_filename(&u, name, 4) == -1);

    // Host header and format
    char buf[300];
    url_parse("h", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "h") == 0);
    url_parse("h:8080", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "h:8080") == 0);
    url_parse("[::1]", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "[::1]") == 0);
    url_parse("[::1]:9/x", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "[::1]:9") == 0);
    CHECK(url_format(&u, buf, sizeof buf) == 0 && strcmp(buf, "http://[::1]:9/x") == 0);
    CHECK(url_format(&u, buf, 5) == -1);
    // https: 443 is the default, 80 is not.
    url_parse("https://h/", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "h") == 0);
    CHECK(url_format(&u, buf, sizeof buf) == 0 && strcmp(buf, "https://h/") == 0);
    url_parse("https://h:80/", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "h:80") == 0);
    url_parse("http://h:443/", &u);
    CHECK(url_host_header(&u, buf, sizeof buf) == 0 && strcmp(buf, "h:443") == 0);

    // redirects
    const char *base = "http://h:81/a/b/c?q=1#f";
    CHECK(resolve(base, "http://other/x", "http://other/x"));
    CHECK(resolve(base, "HTTP://other:8/", "http://other:8/"));
    CHECK(resolve(base, "//other/x", "http://other/x"));
    CHECK(resolve(base, "/x/y", "http://h:81/x/y"));
    CHECK(resolve(base, "/", "http://h:81/"));
    CHECK(resolve(base, "d", "http://h:81/a/b/d"));
    CHECK(resolve(base, "d?x=2", "http://h:81/a/b/d?x=2"));
    CHECK(resolve(base, "./d", "http://h:81/a/b/d"));
    CHECK(resolve(base, "../d", "http://h:81/a/d"));
    CHECK(resolve(base, "../../d", "http://h:81/d"));
    CHECK(resolve(base, "../../../../d", "http://h:81/d"));
    CHECK(resolve(base, "..", "http://h:81/a/"));
    CHECK(resolve(base, ".", "http://h:81/a/b/"));
    CHECK(resolve(base, "d/./e/../f", "http://h:81/a/b/d/f"));
    CHECK(resolve(base, "?z=3", "http://h:81/a/b/c?z=3"));
    CHECK(resolve(base, "", "http://h:81/a/b/c?q=1"));
    CHECK(resolve(base, "#top", "http://h:81/a/b/c?q=1"));
    CHECK(resolve(base, "/x#frag", "http://h:81/x"));
    CHECK(resolve("http://h", "x", "http://h/x"));
    CHECK(resolve("http://h/", "/a/./b/../c", "http://h/a/c"));
    // Between http and https; a scheme-relative URL keeps the base's scheme.
    CHECK(resolve("http://h/", "https://h/x", "https://h/x"));
    CHECK(resolve("https://h/a", "http://g/", "http://g/"));
    CHECK(resolve("https://h/a", "//g/b", "https://g/b"));
    CHECK(resolve("https://h:8443/a/b", "c", "https://h:8443/a/c"));
    {
        url_t b, o;
        url_parse("h", &b);
        CHECK(url_resolve(&b, "https://x/", &o) == URL_OK && o.port == 443
              && strcmp(o.scheme, "https") == 0);
        CHECK(url_resolve(&b, "ftp://x/", &o) == URL_SCHEME);
        CHECK(url_resolve(&b, "a b", &o) == URL_BAD);
    }

    printf("test_url: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
