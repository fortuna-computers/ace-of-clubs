// Host test for httpd_path.c.
#include <stdio.h>
#include <string.h>

#include "httpd_path.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char out[HTTPD_PATH_MAX];

static const char *check(const char *raw)
{
    memset(out, 'x', sizeof out);
    return httpd_path_check(raw, strlen(raw), out);
}

static int ok_as(const char *raw, const char *want)
{
    return check(raw) == NULL && strcmp(out, want) == 0;
}

int main(void)
{
    // decoding
    CHECK(ok_as("/", "/"));
    CHECK(ok_as("/sd/x.txt", "/sd/x.txt"));
    CHECK(ok_as("/sd/my%20file.txt", "/sd/my file.txt"));
    CHECK(ok_as("/sd/%c3%a9t%C3%A9", "/sd/\xc3\xa9t\xc3\xa9"));
    CHECK(ok_as("/sd/dir/", "/sd/dir/"));      // the trailing slash is kept
    CHECK(ok_as("//sd///dir//", "/sd/dir/"));  // "//" folded
    CHECK(ok_as("/sd/.hidden", "/sd/.hidden"));
    CHECK(ok_as("/sd/a..b", "/sd/a..b"));
    CHECK(ok_as("/sd/...", "/sd/..."));

    // refused
    CHECK(check("") != NULL);
    CHECK(check("sd/x") != NULL);
    CHECK(check("http://host/sd") != NULL);
    CHECK(check("/sd/a%2Fb") != NULL);
    CHECK(check("/sd/a%2fb") != NULL);
    CHECK(check("/sd/a%00b") != NULL);
    CHECK(check("/sd/a%zz") != NULL);
    CHECK(check("/sd/a%4") != NULL);
    CHECK(check("/sd/a%") != NULL);
    CHECK(check("/sd/../sys") != NULL);
    CHECK(check("/sd/..") != NULL);
    CHECK(check("/sd/./x") != NULL);
    CHECK(check("/.") != NULL);
    CHECK(check("/sd/%2e%2e/sys") != NULL);
    CHECK(check("/sd/%2E/x") != NULL);

    // length: 255 bytes pass, 256 do not
    char longp[400];
    longp[0] = '/';
    memset(longp + 1, 'a', 254);
    longp[255] = '\0';
    CHECK(check(longp) == NULL && strlen(out) == 255);
    longp[255] = 'a';
    longp[256] = '\0';
    CHECK(check(longp) != NULL);
    // an escape counts as one decoded byte
    memset(longp + 1, 'a', 251);
    strcpy(longp + 252, "%41");
    CHECK(check(longp) == NULL && strlen(out) == 253);

    // encoding
    char enc[64];
    CHECK(httpd_path_encode("a b/c~d-e_f.g", enc, sizeof enc) == 15 && strcmp(enc, "a%20b/c~d-e_f.g") == 0);
    CHECK(httpd_path_encode("\xc3\xa9", enc, sizeof enc) == 6 && strcmp(enc, "%C3%A9") == 0);
    CHECK(httpd_path_encode("<a&b>\"", enc, sizeof enc) > 0 && strcmp(enc, "%3Ca%26b%3E%22") == 0);
    CHECK(httpd_path_encode("abc", enc, 4) == 3);
    CHECK(httpd_path_encode("abc", enc, 3) == -1);
    CHECK(httpd_path_encode(" ", enc, 3) == -1);
    CHECK(httpd_path_encode("", enc, 1) == 0 && enc[0] == '\0');

    // MIME
    CHECK(strcmp(httpd_mime("/sd/index.html"), "text/html; charset=utf-8") == 0);
    CHECK(strcmp(httpd_mime("/sd/INDEX.HTM"), "text/html; charset=utf-8") == 0);
    CHECK(strcmp(httpd_mime("/sd/main.c"), "text/plain; charset=utf-8") == 0);
    CHECK(strcmp(httpd_mime("/sd/x.Lua"), "text/plain; charset=utf-8") == 0);
    CHECK(strcmp(httpd_mime("/sd/a.png"), "image/png") == 0);
    CHECK(strcmp(httpd_mime("/sd/a.JPEG"), "image/jpeg") == 0);
    CHECK(strcmp(httpd_mime("/sd/a.tar.gz"), "application/gzip") == 0);
    CHECK(strcmp(httpd_mime("/sd/song.mp3"), "audio/mpeg") == 0);
    CHECK(strcmp(httpd_mime("/sd/noext"), "application/octet-stream") == 0);
    CHECK(strcmp(httpd_mime("/sd/dir.html/file"), "application/octet-stream") == 0);
    CHECK(strcmp(httpd_mime("/sd/x.exe"), "application/octet-stream") == 0);

    // Destination headers (MOVE)
    char d[HTTPD_PATH_MAX];
    CHECK(httpd_dest_path("/sd/new.txt", d, sizeof d) == NULL && strcmp(d, "/sd/new.txt") == 0);
    CHECK(httpd_dest_path("http://192.168.1.40/sd/a%20b", d, sizeof d) == NULL && strcmp(d, "/sd/a b") == 0);
    CHECK(httpd_dest_path("http://ace:8080/sd/x/", d, sizeof d) == NULL && strcmp(d, "/sd/x/") == 0);
    CHECK(httpd_dest_path("HTTP://ace/sd/x?y=1", d, sizeof d) == NULL && strcmp(d, "/sd/x") == 0);
    CHECK(httpd_dest_path("https://ace/sd/%C3%A9", d, sizeof d) == NULL && strcmp(d, "/sd/\xc3\xa9") == 0);
    CHECK(httpd_dest_path("/sd/x#frag", d, sizeof d) == NULL && strcmp(d, "/sd/x") == 0);
    CHECK(httpd_dest_path("http://ace", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("http://ace?x", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("sd/x", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("ftp://ace/sd/x", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("/sd/../sys/x", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("http://ace/sd/a%2Fb", d, sizeof d) != NULL);
    CHECK(httpd_dest_path("/sd/x", d, 16) != NULL);

    printf("test_httpd_path: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
