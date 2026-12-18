// Host test for ftp_url.c, ftp_reply.c and ftp_list.c.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ftp_list.h"
#include "ftp_reply.h"
#include "ftp_url.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static time_t at(int y, int mo, int d, int h, int mi)
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi };
    return timegm(&tm);
}

static int url_err(const char *t)
{
    ftp_url_t u;
    errno = 0;
    return ftp_url_parse(t, &u) == -1 ? errno : 0;
}

static void test_url(void)
{
    ftp_url_t u;
    CHECK(ftp_url_parse("ftp://example.com", &u) == 0);
    CHECK(!strcmp(u.host, "example.com") && u.port == 21 && !u.user[0] && !strcmp(u.path, "/") && u.dir);
    CHECK(ftp_url_parse("ftp://h:2121/x", &u) == 0 && u.port == 2121 && !strcmp(u.path, "/x") && !u.dir);
    CHECK(ftp_url_parse("ftp://bob@h/", &u) == 0 && !strcmp(u.user, "bob") && !u.pass[0]);
    CHECK(ftp_url_parse("ftp://bob:p%40ss@h:21/a", &u) == 0 && !strcmp(u.user, "bob") &&
          !strcmp(u.pass, "p@ss") && !strcmp(u.host, "h"));
    CHECK(ftp_url_parse("ftp://[::1]:2121/", &u) == 0 && !strcmp(u.host, "::1") && u.port == 2121);
    CHECK(ftp_url_parse("ftp://[::1]", &u) == 0 && !strcmp(u.host, "::1") && u.port == 21);
    CHECK(ftp_url_parse("ftp://h/pub/", &u) == 0 && !strcmp(u.path, "/pub/") && u.dir);
    CHECK(ftp_url_parse("ftp://h/pub/a%20b", &u) == 0 && !strcmp(u.path, "/pub/a b") && !u.dir);
    CHECK(ftp_url_parse("FTP://H/x", &u) == 0 && !strcmp(u.host, "H"));
    CHECK(url_err("http://h/") == EINVAL);
    CHECK(url_err("ftp://") == EINVAL);
    CHECK(url_err("ftp:///x") == EINVAL);
    CHECK(url_err("ftp://h:0") == EINVAL);
    CHECK(url_err("ftp://h:70000") == EINVAL);
    CHECK(url_err("ftp://h:x/") == EINVAL);
    CHECK(url_err("ftp://h/%zz") == EINVAL);
    CHECK(url_err("ftp://h/%2") == EINVAL);
    CHECK(url_err("ftp://h/%00") == EINVAL);
    CHECK(url_err("ftp://h/%0d") == EINVAL);
    CHECK(url_err("ftp://h/%0A") == EINVAL);
    CHECK(url_err("ftp://h/x;type=a") == EINVAL);
    char big[400] = "ftp://";
    memset(big + 6, 'a', 300);
    strcpy(big + 306, "/");
    CHECK(url_err(big) == ENAMETOOLONG);

    char out[600];
    CHECK(ftp_url_parse("ftp://bob:secret@h:21/a b/c%25", &u) == 0);
    CHECK(ftp_url_format(&u, out, sizeof out) == 0 && !strcmp(out, "ftp://bob:secret@h/a%20b/c%25"));
    strcpy(u.pass, "p@ss:w/d%");
    CHECK(ftp_url_format(&u, out, sizeof out) == 0 && !strcmp(out, "ftp://bob:p%40ss%3Aw%2Fd%25@h/a%20b/c%25"));
    ftp_url_t back;
    CHECK(ftp_url_parse(out, &back) == 0 && !strcmp(back.user, "bob") && !strcmp(back.pass, "p@ss:w/d%"));
    u.user[0] = 0;
    CHECK(ftp_url_format(&u, out, sizeof out) == 0 && !strcmp(out, "ftp://h/a%20b/c%25"));
    strcpy(u.user, "bob");
    u.pass[0] = 0;
    CHECK(ftp_url_format(&u, out, sizeof out) == 0 && !strcmp(out, "ftp://bob@h/a%20b/c%25"));
    strcpy(u.pass, "secret");
    char tight[20];
    errno = 0;
    CHECK(ftp_url_format(&u, tight, sizeof tight) == -1 && errno == ENAMETOOLONG);
    CHECK(ftp_url_parse("ftp://[::1]:2121/pub/", &u) == 0);
    CHECK(ftp_url_format(&u, out, sizeof out) == 0 && !strcmp(out, "ftp://[::1]:2121/pub/"));
    char small[8];
    errno = 0;
    CHECK(ftp_url_format(&u, small, sizeof small) == -1 && errno == ENAMETOOLONG);
}

static int feed_all(ftp_reply *r, const char *s, bool *done)
{
    return ftp_reply_feed(r, s, strlen(s), done);
}

static void test_reply(void)
{
    ftp_reply r;
    bool done;
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "220 Welcome\r\n", &done) == 13 && done && r.code == 220 && !strcmp(r.text, "Welcome"));
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "200 ok\n", &done) == 7 && done && r.code == 200 && !strcmp(r.text, "ok"));
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "220 partial", &done) == 11 && !done);
    CHECK(feed_all(&r, " line\r\n", &done) == 7 && done && !strcmp(r.text, "partial line"));

    const char *multi = "211-Features:\r\n MLST type*;size*;\r\n 123 odd\r\n UTF8\r\n211 End\r\n";
    ftp_reply_init(&r);
    CHECK(feed_all(&r, multi, &done) == (int)strlen(multi) && done && r.code == 211);
    CHECK(!strcmp(r.text, "Features:\n MLST type*;size*;\n 123 odd\n UTF8\nEnd"));
    CHECK(ftp_parse_feat(r.text) == (FTP_FEAT_MLSD | FTP_FEAT_UTF8));

    // Split at every byte: the same reply.
    ftp_reply_init(&r);
    int n = (int)strlen(multi);
    int dones = 0;
    for (int i = 0; i < n; i++) {
        CHECK(ftp_reply_feed(&r, multi + i, 1, &done) == 1);
        dones += done;
    }
    CHECK(dones == 1 && done && r.code == 211 && !strcmp(r.text, "Features:\n MLST type*;size*;\n 123 odd\n UTF8\nEnd"));

    // Two replies in one buffer.
    const char *two = "150 Opening\r\n226 Done\r\n";
    ftp_reply_init(&r);
    int used = feed_all(&r, two, &done);
    CHECK(done && used == 13 && r.code == 150);
    int used2 = ftp_reply_feed(&r, two + used, strlen(two) - (size_t)used, &done);
    CHECK(done && used2 == 10 && r.code == 226 && !strcmp(r.text, "Done"));

    // A line longer than the buffer is cut.
    char *longline = malloc(5100);
    memcpy(longline, "200 ", 4);
    memset(longline + 4, 'x', 5000);
    strcpy(longline + 5004, "\r\n");
    ftp_reply_init(&r);
    CHECK(feed_all(&r, longline, &done) > 0 && done && r.code == 200 && strlen(r.text) > 500 &&
          strlen(r.text) < FTP_REPLY_MAX);
    free(longline);

    errno = 0;
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "hello\r\n", &done) == -1 && errno == EPROTO);
    errno = 0;
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "700 no\r\n", &done) == -1 && errno == EPROTO);
    errno = 0;
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "200no\r\n", &done) == -1 && errno == EPROTO);
    ftp_reply_init(&r);
    CHECK(feed_all(&r, "230\r\n", &done) == 5 && done && r.code == 230 && !r.text[0]);

    CHECK(ftp_parse_epsv("229 Entering Extended Passive Mode (|||6446|)") == 6446);
    CHECK(ftp_parse_epsv("Entering (!!!21!)") == 21);
    CHECK(ftp_parse_epsv("(|||0|)") == -1);
    CHECK(ftp_parse_epsv("(|||123") == -1);
    CHECK(ftp_parse_epsv("(|!|123|)") == -1);
    CHECK(ftp_parse_epsv("no parens") == -1 && errno == EPROTO);
    CHECK(ftp_parse_pasv("227 Entering Passive Mode (10,0,0,5,25,110)") == 25 * 256 + 110);
    CHECK(ftp_parse_pasv("Entering Passive Mode (1,2,3,4,5,6).") == 5 * 256 + 6);
    CHECK(ftp_parse_pasv("227 =1,2,3,4,5,6") == 5 * 256 + 6);
    CHECK(ftp_parse_pasv("(1,2,3,4,5,256)") == -1);
    CHECK(ftp_parse_pasv("(1,2,3,4,0,0)") == -1);
    CHECK(ftp_parse_pasv("(1,2,3,4,5)") == -1);
    CHECK(ftp_parse_pasv("nothing") == -1);

    CHECK(ftp_parse_feat("Features:\n mlst type*;modify*;\n utf8\n size\n epsv\nEnd") ==
          (FTP_FEAT_MLSD | FTP_FEAT_UTF8 | FTP_FEAT_SIZE | FTP_FEAT_EPSV));
    CHECK(ftp_parse_feat("Features:\n SIZEX\nEnd") == 0);
    CHECK(ftp_parse_feat("") == 0);
}

static void test_mlsd(void)
{
    ftp_entry e;
    CHECK(ftp_list_parse_mlsd("type=file;size=1234;modify=20261217100422; a file.txt", &e) == 1);
    CHECK(e.type == FTP_FILE && e.size == 1234 && e.mtime == at(2026, 12, 17, 10, 4) + 22 && !strcmp(e.name, "a file.txt"));
    free(e.name);
    CHECK(ftp_list_parse_mlsd("Type=DIR;Modify=20200101000000.123; sub", &e) == 1);
    CHECK(e.type == FTP_DIR && e.size == -1 && e.mtime == at(2020, 1, 1, 0, 0) && !strcmp(e.name, "sub"));
    free(e.name);
    CHECK(ftp_list_parse_mlsd("type=cdir;modify=20200101000000; .", &e) == 0);
    CHECK(ftp_list_parse_mlsd("type=pdir;modify=20200101000000; ..", &e) == 0);
    CHECK(ftp_list_parse_mlsd("size=5;type=OS.unix=slink:/etc/x;perm=r; ln", &e) == 1 && e.type == FTP_LINK && e.size == 5);
    free(e.name);
    CHECK(ftp_list_parse_mlsd("modify=20200101000000;size=7;type=file; a;b ;c", &e) == 1);
    CHECK(e.size == 7 && !strcmp(e.name, "a;b ;c"));
    free(e.name);
    CHECK(ftp_list_parse_mlsd("type=dir;sizd=4096; d", &e) == 1 && e.size == 4096);
    free(e.name);
    CHECK(ftp_list_parse_mlsd("type=OS.unix=chr; tty", &e) == 1 && e.type == FTP_OTHER);
    free(e.name);
    CHECK(ftp_list_parse_mlsd("garbage", &e) == -1);
    CHECK(ftp_list_parse_mlsd("type=file;size=1;name", &e) == -1);
    CHECK(ftp_list_parse_mlsd("size=1; name", &e) == -1);
}

static void test_list(void)
{
    ftp_entry e;
    time_t now = at(2026, 12, 17, 12, 0);
    CHECK(ftp_list_parse_line("-rw-r--r-- 1 user group 1234 Dec 17 10:04 hello.txt", now, &e) == 1);
    CHECK(e.type == FTP_FILE && e.size == 1234 && e.mtime == at(2026, 12, 17, 10, 4) && !strcmp(e.name, "hello.txt"));
    free(e.name);
    CHECK(ftp_list_parse_line("drwxr-xr-x 2 u g 4096 Jan  5  2025 My Folder", now, &e) == 1);
    CHECK(e.type == FTP_DIR && e.mtime == at(2025, 1, 5, 0, 0) && !strcmp(e.name, "My Folder"));
    free(e.name);
    CHECK(ftp_list_parse_line("lrwxrwxrwx 1 u g 7 Mar 3 09:00 link -> target dir", now, &e) == 1);
    CHECK(e.type == FTP_LINK && !strcmp(e.name, "link"));
    free(e.name);
    // No year: Dec 31 seen on Jan 2 is last year; seen in December it is this year.
    CHECK(ftp_list_parse_line("-rw-r--r-- 1 u g 1 Dec 31 23:00 old", at(2027, 1, 2, 8, 0), &e) == 1);
    CHECK(e.mtime == at(2026, 12, 31, 23, 0));
    free(e.name);
    CHECK(ftp_list_parse_line("-rw-r--r-- 1 u g 1 Dec 18 01:00 soon", now, &e) == 1 && e.mtime == at(2026, 12, 18, 1, 0));
    free(e.name);
    CHECK(ftp_list_parse_line("-rw-r--r-- 1 u g 1 Dec 19 01:00 future", now, &e) == 1);
    CHECK(e.mtime == at(2025, 12, 19, 1, 0));
    free(e.name);
    CHECK(ftp_list_parse_line("-rw-r--r--   1 owner 1234 Dec 17 10:04 four columns", now, &e) == 1);
    CHECK(e.size == 1234 && !strcmp(e.name, "four columns"));
    free(e.name);
    CHECK(ftp_list_parse_line("total 12", now, &e) == 0);
    CHECK(ftp_list_parse_line("drwxr-xr-x 2 u g 4096 Dec 17 10:04 .", now, &e) == 0);
    CHECK(ftp_list_parse_line("drwxr-xr-x 2 u g 4096 Dec 17 10:04 ..", now, &e) == 0);
    CHECK(ftp_list_parse_line("crw-rw-rw- 1 root root 1, 3 Dec 17 10:04 null", now, &e) == -1 ||
          (free(e.name), 1));
    CHECK(ftp_list_parse_line("crw-rw-rw- 1 root root 5 Dec 17 10:04 tty", now, &e) == 1 && e.type == FTP_OTHER);
    free(e.name);

    CHECK(ftp_list_parse_line("12-17-26  10:04AM       <DIR>          docs", now, &e) == 1);
    CHECK(e.type == FTP_DIR && e.mtime == at(2026, 12, 17, 10, 4) && !strcmp(e.name, "docs"));
    free(e.name);
    CHECK(ftp_list_parse_line("12-17-26  01:30PM                 1234 a b.txt", now, &e) == 1);
    CHECK(e.type == FTP_FILE && e.size == 1234 && e.mtime == at(2026, 12, 17, 13, 30) && !strcmp(e.name, "a b.txt"));
    free(e.name);
    CHECK(ftp_list_parse_line("12-31-99  12:00AM  5 y2k", now, &e) == 1 && e.mtime == at(1999, 12, 31, 0, 0));
    free(e.name);
    CHECK(ftp_list_parse_line("this is not a listing line", now, &e) == -1);
    CHECK(ftp_list_parse_line("drwx", now, &e) == -1);
    CHECK(ftp_list_parse_line("", now, &e) == 0);

    ftp_entry *v = calloc(2, sizeof *v);
    v[0].name = strdup("a");
    v[1].name = strdup("b");
    ftp_entries_free(v, 2);
    ftp_entries_free(NULL, 0);
}

int main(void)
{
    test_url();
    test_reply();
    test_mlsd();
    test_list();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
