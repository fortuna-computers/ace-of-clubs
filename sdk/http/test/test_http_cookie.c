// Host test of the cookie jar (task 14.3c).
#include "http_cookie.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

#define NOW ((time_t)1800000000)    // 2027-01-15 08:00:00 GMT

static char out[8192];

static const char *hdr(http_jar *j, const char *url, time_t now)
{
    CHECK(http_jar_header(j, url, now, out, sizeof out) >= 0);
    return out;
}

static void matching(void)
{
    http_jar *j = http_jar_new();
    // host-only: no Domain
    CHECK(http_jar_set(j, "http://www.example.com/a/b", "k=v", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://www.example.com/a/x", NOW), "k=v") == 0);
    CHECK(strcmp(hdr(j, "http://www.example.com/a", NOW), "k=v") == 0);  // default path is /a
    CHECK(strcmp(hdr(j, "http://www.example.com/ab", NOW), "") == 0);
    CHECK(strcmp(hdr(j, "http://sub.www.example.com/a/", NOW), "") == 0); // host-only
    CHECK(strcmp(hdr(j, "http://example.com/a/", NOW), "") == 0);
    CHECK(strcmp(hdr(j, "http://WWW.Example.com/a/c?q=1", NOW), "k=v") == 0);

    // Domain: subdomains match, a path boundary is a slash
    CHECK(http_jar_set(j, "http://www.example.com/", "d=1; Domain=.Example.com; Path=/p", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://a.b.example.com/p", NOW), "d=1") == 0);
    CHECK(strcmp(hdr(j, "http://example.com/p/q", NOW), "d=1") == 0);
    CHECK(strcmp(hdr(j, "http://example.com/pq", NOW), "") == 0);
    CHECK(strcmp(hdr(j, "http://notexample.com/p", NOW), "") == 0);

    // longer paths first, then older first
    CHECK(http_jar_set(j, "http://example.com/", "a=1; Path=/", NOW) == 0);
    CHECK(http_jar_set(j, "http://example.com/", "b=2; Path=/x/y", NOW) == 0);
    CHECK(http_jar_set(j, "http://example.com/", "c=3; Path=/", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/x/y/z", NOW), "b=2; a=1; c=3") == 0);
    http_jar_free(j);
}

static void secure_and_rejects(void)
{
    http_jar *j = http_jar_new();
    CHECK(http_jar_set(j, "https://example.com/", "s=1; Secure; HttpOnly", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW), "") == 0);
    CHECK(strcmp(hdr(j, "https://example.com/", NOW), "s=1") == 0);

    // a Domain of another site, of a bare TLD, with no dot, or a sub-host of the host: rejected
    CHECK(http_jar_set(j, "http://example.com/", "x=1; Domain=evil.com", NOW) == -1);
    CHECK(http_jar_set(j, "http://example.com/", "x=1; Domain=com", NOW) == -1);
    CHECK(http_jar_set(j, "http://localhost/", "x=1; Domain=localhost", NOW) == -1);
    CHECK(http_jar_set(j, "http://example.com/", "x=1; Domain=www.example.com", NOW) == -1);
    CHECK(http_jar_set(j, "http://10.0.0.5/", "x=1; Domain=0.0.5", NOW) == -1);
    CHECK(http_jar_set(j, "http://10.0.0.5/", "x=1; Domain=10.0.0.5", NOW) == 0);
    // no name=value, empty name, a bad URL
    CHECK(http_jar_set(j, "http://example.com/", "novalue", NOW) == -1);
    CHECK(http_jar_set(j, "http://example.com/", "=v", NOW) == -1);
    CHECK(http_jar_set(j, "ftp://example.com/", "a=b", NOW) == -1);
    CHECK(http_jar_count(j) == 2);
    // an empty value is a cookie
    CHECK(http_jar_set(j, "http://example.com/", "e=", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW), "e=") == 0);
    http_jar_free(j);
}

static void expiry(void)
{
    http_jar *j = http_jar_new();
    CHECK(http_jar_set(j, "http://example.com/", "m=1; Max-Age=60", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW + 59), "m=1") == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW + 60), "") == 0);
    CHECK(http_jar_count(j) == 0);       // purged

    // Expires: 2027-01-15 10:00:00 GMT is NOW + 7200 s
    CHECK(http_jar_set(j, "http://example.com/", "e=1; Expires=Fri, 15 Jan 2027 10:00:00 GMT", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW + 7199), "e=1") == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW + 7200), "") == 0);
    // the old format with dashes and a two-digit year
    CHECK(http_jar_set(j, "http://example.com/", "o=1; Expires=Friday, 15-Jan-27 10:00:00 GMT", NOW) == 0);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW + 100), "o=1") == 0);
    // Max-Age wins over Expires
    CHECK(http_jar_set(j, "http://example.com/", "w=1; Expires=Fri, 15 Jan 2027 10:00:00 GMT; Max-Age=10", NOW) == 0);
    CHECK(strstr(hdr(j, "http://example.com/", NOW + 20), "w=1") == NULL);
    // an Expires in the past, and one that cannot be read, are expired
    CHECK(http_jar_set(j, "http://example.com/", "p=1; Expires=Thu, 01 Jan 1970 00:00:01 GMT", NOW) == 0);
    CHECK(http_jar_set(j, "http://example.com/", "q=1; Expires=garbage", NOW) == 0);
    CHECK(strstr(hdr(j, "http://example.com/", NOW + 20), "p=1") == NULL);
    CHECK(strstr(hdr(j, "http://example.com/", NOW + 20), "q=1") == NULL);
    http_jar_free(j);
}

static void replace_and_delete(void)
{
    http_jar *j = http_jar_new();
    CHECK(http_jar_set(j, "http://example.com/", "a=1", NOW) == 0);
    CHECK(http_jar_set(j, "http://example.com/", "b=2", NOW) == 0);
    CHECK(http_jar_set(j, "http://example.com/", "a=3", NOW) == 0);      // replaces, keeps its place
    CHECK(http_jar_count(j) == 2);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW), "a=3; b=2") == 0);
    // same name on another path or domain is another cookie
    CHECK(http_jar_set(j, "http://example.com/", "a=4; Path=/z", NOW) == 0);
    CHECK(http_jar_count(j) == 3);
    // a Domain cookie of the same domain string and path replaces the host-only one
    CHECK(http_jar_set(j, "http://example.com/", "a=5; Domain=example.com", NOW) == 0);
    CHECK(http_jar_count(j) == 3);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW), "a=5; b=2") == 0);
    // deletion by Max-Age=0 removes the cookie of the same name, domain and path
    CHECK(http_jar_set(j, "http://example.com/", "a=; Max-Age=0", NOW) == 0);
    CHECK(http_jar_count(j) == 2);
    CHECK(strcmp(hdr(j, "http://example.com/", NOW), "b=2") == 0);
    CHECK(strcmp(hdr(j, "http://example.com/z", NOW), "a=4; b=2") == 0);
    CHECK(http_jar_set(j, "http://example.com/", "nothing=; Max-Age=-5", NOW) == 0);
    CHECK(http_jar_count(j) == 2);
    // a header that does not fit
    char small[3];
    CHECK(http_jar_header(j, "http://example.com/", NOW, small, sizeof small) == -1);
    http_jar_free(j);
}

static void cap(void)
{
    http_jar *j = http_jar_new();
    char c[64];
    for (int i = 0; i < HTTP_JAR_MAX + 20; i++) {
        snprintf(c, sizeof c, "n%d=v", i);
        CHECK(http_jar_set(j, "http://example.com/", c, NOW) == 0);
    }
    CHECK(http_jar_count(j) == HTTP_JAR_MAX);
    hdr(j, "http://example.com/", NOW);
    CHECK(strstr(out, "n0=") == NULL && strstr(out, "n19=") == NULL);   // the oldest are gone
    CHECK(strstr(out, "n20=v") != NULL && strstr(out, "n319=v") != NULL);
    http_jar_free(j);
}

static void files(void)
{
    char path[] = "/tmp/test_http_cookie_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    http_jar *j = http_jar_new();
    http_jar_set(j, "https://www.example.com/", "keep=1; Max-Age=3600; Secure; HttpOnly", NOW);
    http_jar_set(j, "http://www.example.com/", "sub=2; Domain=example.com; Path=/p; Max-Age=3600", NOW);
    http_jar_set(j, "http://www.example.com/", "empty=; Max-Age=3600", NOW);
    http_jar_set(j, "http://www.example.com/", "session=3", NOW);                 // not saved
    http_jar_set(j, "http://www.example.com/", "old=4; Max-Age=10", NOW);         // expired by then
    CHECK(http_jar_save(j, path, NOW + 20) == 3);
    http_jar_free(j);

    j = http_jar_new();
    CHECK(http_jar_load(j, path) == 3);
    hdr(j, "https://www.example.com/p/x", NOW + 30);
    CHECK(strstr(out, "keep=1") != NULL && strstr(out, "empty=") != NULL && strstr(out, "session") == NULL);
    CHECK(strcmp(hdr(j, "http://other.example.com/p", NOW + 30), "sub=2") == 0);   // the Domain survived
    CHECK(strcmp(hdr(j, "http://www.example.com/", NOW + 30), "empty=") == 0);      // host-only, Secure kept
    // the file is curl's format
    FILE *f = fopen(path, "r");
    char line[512], all[2048] = "";
    while (f != NULL && fgets(line, sizeof line, f) != NULL)
        strcat(all, line);
    if (f != NULL)
        fclose(f);
    CHECK(strstr(all, "#HttpOnly_www.example.com\tFALSE\t/\tTRUE\t1800003600\tkeep\t1\n") != NULL);
    CHECK(strstr(all, ".example.com\tTRUE\t/p\tFALSE\t1800003600\tsub\t2\n") != NULL);
    http_jar_free(j);

    CHECK(http_jar_load(http_jar_new(), "/nonexistent/cookies.txt") == -1);
    unlink(path);
}

int main(void)
{
    matching();
    secure_and_rejects();
    expiry();
    replace_and_delete();
    cap();
    files();
    if (failed == 0)
        printf("test_http_cookie: ok\n");
    return failed != 0;
}
