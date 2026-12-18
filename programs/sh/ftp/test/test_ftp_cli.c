// Host test for ftp_fmt.c (17.2b): the long listing line and the word splitter.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ftp_fmt.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int split(const char *text, char **w, int max, char *buf, size_t size)
{
    snprintf(buf, size, "%s", text);
    return ftp_split_words(buf, w, max);
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    char out[128];
    ftp_entry e = { .name = "pub", .type = FTP_DIR, .size = -1, .mtime = 1781690640 };   // 2026-06-17 09:24 UTC
    CHECK(ftp_fmt_long(&e, out, sizeof out) == 0);
    struct tm tm; time_t t = e.mtime; gmtime_r(&t, &tm);
    char want[128], date[32];
    strftime(date, sizeof date, "%Y-%m-%d %H:%M", &tm);
    snprintf(want, sizeof want, "d          -  %s  pub", date);
    CHECK(strcmp(out, want) == 0);

    ftp_entry f = { .name = "a b.txt", .type = FTP_FILE, .size = 12345, .mtime = 0 };
    CHECK(ftp_fmt_long(&f, out, sizeof out) == 0);
    CHECK(strcmp(out, "-      12345  ?                 a b.txt") == 0);
    f.type = FTP_LINK;
    CHECK(ftp_fmt_long(&f, out, sizeof out) == 0 && out[0] == 'l');
    CHECK(ftp_fmt_long(&f, out, 10) == -1);

    char buf[128], *w[4];
    CHECK(split("", w, 4, buf, sizeof buf) == 0);
    CHECK(split("  \t \n", w, 4, buf, sizeof buf) == 0);
    CHECK(split("get a b\n", w, 4, buf, sizeof buf) == 3 && !strcmp(w[0], "get") && !strcmp(w[2], "b") && w[3] == NULL);
    CHECK(split("  cd   \"my dir\"  ", w, 4, buf, sizeof buf) == 2 && !strcmp(w[1], "my dir"));
    CHECK(split("put a\"b c\"d", w, 4, buf, sizeof buf) == 2 && !strcmp(w[1], "ab cd"));
    CHECK(split("put \"a\\\"b\"", w, 4, buf, sizeof buf) == 2 && !strcmp(w[1], "a\"b"));
    CHECK(split("put \"\"", w, 4, buf, sizeof buf) == 2 && w[1][0] == '\0');
    CHECK(split("cd \"open", w, 4, buf, sizeof buf) == -1);
    CHECK(split("a b c d", w, 3, buf, sizeof buf) == -1);
    CHECK(split("a b c", w, 3, buf, sizeof buf) == 3);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
