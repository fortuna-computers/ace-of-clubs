// Host test for Notepad's pure parts (np_text.c) and file I/O (np_file.c).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "np_file.h"
#include "np_text.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_check(void)
{
    size_t bad = 99;
    CHECK(np_check("", 0, &bad) == 0);
    CHECK(np_check("hello", 5, &bad) == 0);
    CHECK(np_check("h\xC3\xA9llo \xE2\x82\xAC \xF0\x9F\x98\x80", 15, &bad) == 0);
    CHECK(np_check("abcde\0f", 7, &bad) == -1 && bad == 5);
    CHECK(np_check("ab\xC3", 3, &bad) == -1 && bad == 2);
    CHECK(np_check("a\xC0\x80", 3, &bad) == -1 && bad == 1);
    CHECK(np_check("\xED\xA0\x80", 3, &bad) == -1 && bad == 0);   // a surrogate
    CHECK(np_check("\xFF", 1, &bad) == -1 && bad == 0);
}

static void test_crlf(void)
{
    CHECK(np_is_crlf("a\r\nb\n", 5));
    CHECK(!np_is_crlf("a\nb\r\n", 5));
    CHECK(!np_is_crlf("abc", 3));
    CHECK(np_is_crlf("\r\n", 2));
    char a[] = "a\r\nb\r\n";
    size_t n = np_strip_cr(a, 6);
    CHECK(n == 4 && memcmp(a, "a\nb\n", 4) == 0);
    char b[] = "a\rb";
    CHECK(np_strip_cr(b, 3) == 3 && memcmp(b, "a\rb", 3) == 0);
    char c[] = "\r\r\n";
    n = np_strip_cr(c, 3);
    CHECK(n == 2 && memcmp(c, "\r\n", 2) == 0);
    char *out = np_to_crlf("a\nb", &n);
    CHECK(out != NULL && n == 4 && strcmp(out, "a\r\nb") == 0);
    free(out);
    out = np_to_crlf("", &n);
    CHECK(out != NULL && n == 0 && out[0] == '\0');
    free(out);
    out = np_to_crlf("x\n\ny\n", &n);
    char *rt = strdup(out);
    CHECK(np_strip_cr(rt, n) == 5 && memcmp(rt, "x\n\ny\n", 5) == 0);
    free(rt);
    free(out);
}

static void test_position(void)
{
    unsigned ln, col;
    np_line_col("ab\ncd", 0, &ln, &col);
    CHECK(ln == 1 && col == 1);
    np_line_col("ab\ncd", 3, &ln, &col);
    CHECK(ln == 2 && col == 1);
    np_line_col("ab\ncd", 4, &ln, &col);
    CHECK(ln == 2 && col == 2);
    np_line_col("\xC3\xA9x", 3, &ln, &col);               // after "é" and "x"
    CHECK(ln == 1 && col == 3);
    np_line_col("\xC3\xA9x", 2, &ln, &col);
    CHECK(ln == 1 && col == 2);
    np_line_col("a\n", 2, &ln, &col);
    CHECK(ln == 2 && col == 1);

    CHECK(np_line_start("ab\ncd", 1) == 0);
    CHECK(np_line_start("ab\ncd", 2) == 3);
    CHECK(np_line_start("ab\ncd", 3) == SIZE_MAX);
    CHECK(np_line_start("ab\n", 2) == 3);                 // the empty last line
    CHECK(np_line_start("ab\n", 3) == SIZE_MAX);
    CHECK(np_line_start("", 1) == 0);
}

static void test_title(void)
{
    char t[64];
    np_title(t, sizeof t, "", false);
    CHECK(strcmp(t, "Untitled - Notepad") == 0);
    np_title(t, sizeof t, NULL, true);
    CHECK(strcmp(t, "*Untitled - Notepad") == 0);
    np_title(t, sizeof t, "/sd/docs/a.txt", false);
    CHECK(strcmp(t, "a.txt - Notepad") == 0);
    np_title(t, sizeof t, "b.txt", true);
    CHECK(strcmp(t, "*b.txt - Notepad") == 0);
}

static void put(const char *path, const void *data, size_t n)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || write(fd, data, n) != (ssize_t)n) { puts("put failed"); exit(1); }
    close(fd);
}

static void test_file(void)
{
    char dir[] = "/tmp/test_notepad_XXXXXX";
    if (mkdtemp(dir) == NULL) { puts("mkdtemp failed"); exit(1); }
    char path[300], err[200] = "";
    np_doc d;

    snprintf(path, sizeof path, "%s/missing", dir);
    CHECK(np_load(path, &d, err, sizeof err) == -1 && errno == ENOENT && err[0] == '\0');

    snprintf(path, sizeof path, "%s/lf.txt", dir);
    put(path, "one\ntwo\n", 8);
    CHECK(np_load(path, &d, err, sizeof err) == 0 && !d.crlf && strcmp(d.text, "one\ntwo\n") == 0);
    free(d.text);

    snprintf(path, sizeof path, "%s/crlf.txt", dir);
    put(path, "one\r\ntwo\r\n", 10);
    CHECK(np_load(path, &d, err, sizeof err) == 0 && d.crlf && strcmp(d.text, "one\ntwo\n") == 0);
    CHECK(np_save(path, d.text, d.crlf, err, sizeof err) == 0);
    free(d.text);
    char back[32] = "";
    int fd = open(path, O_RDONLY);
    ssize_t n = read(fd, back, sizeof back);
    close(fd);
    CHECK(n == 10 && memcmp(back, "one\r\ntwo\r\n", 10) == 0);

    snprintf(path, sizeof path, "%s/bin", dir);
    put(path, "ab\0cd", 5);
    CHECK(np_load(path, &d, err, sizeof err) == -1 && strstr(err, "not a text file (byte 2)") != NULL);

    snprintf(path, sizeof path, "%s/big", dir);
    char *big = malloc(NP_MAX + 1);
    memset(big, 'x', NP_MAX + 1);
    put(path, big, NP_MAX);
    CHECK(np_load(path, &d, err, sizeof err) == 0);
    free(d.text);
    put(path, big, NP_MAX + 1);
    err[0] = '\0';
    CHECK(np_load(path, &d, err, sizeof err) == -1 && strstr(err, "64 KB") != NULL);
    free(big);

    snprintf(path, sizeof path, "%s/nodir/x", dir);
    CHECK(np_save(path, "x", false, err, sizeof err) == -1 && strstr(err, "No such") != NULL);

    snprintf(path, sizeof path, "%s/lf.txt", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/crlf.txt", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/bin", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/big", dir);
    unlink(path);
    rmdir(dir);
}

static bool F(const char *txt, size_t off, const char *w, unsigned fl, size_t *s, size_t *e)
{
    return np_find(txt, strlen(txt), off, w, fl, s, e);
}

static void test_find(void)
{
    size_t s, e;
    CHECK(F("abcabc", 0, "bc", 0, &s, &e) && s == 1 && e == 3);
    CHECK(F("abcabc", 3, "bc", 0, &s, &e) && s == 4 && e == 6);
    CHECK(!F("abcabc", 6, "bc", 0, &s, &e));
    CHECK(F("abcabc", 6, "bc", NP_FIND_WRAP, &s, &e) && s == 1 && e == 3);
    CHECK(F("abcabc", 6, "bc", NP_FIND_UP, &s, &e) && s == 4 && e == 6);
    CHECK(F("abcabc", 4, "bc", NP_FIND_UP, &s, &e) && s == 1 && e == 3);
    CHECK(!F("abcabc", 1, "bc", NP_FIND_UP, &s, &e));
    CHECK(F("abcabc", 1, "bc", NP_FIND_UP | NP_FIND_WRAP, &s, &e) && s == 4 && e == 6);
    CHECK(!F("ABC", 0, "abc", NP_FIND_CASE, &s, &e));
    CHECK(F("ABC", 0, "abc", 0, &s, &e) && s == 0 && e == 3);
    const char *w = "cat concat cat_x cat.";
    CHECK(F(w, 0, "cat", NP_FIND_WORD, &s, &e) && s == 0);
    CHECK(F(w, 3, "cat", NP_FIND_WORD, &s, &e) && s == 17 && e == 20);
    CHECK(!F(w, 20, "cat", NP_FIND_WORD, &s, &e));
    CHECK(!F("\xC3\xA9x", 0, "x", NP_FIND_WORD, &s, &e));
    CHECK(F("a \xC3\xA9 b", 0, "\xC3\xA9", 0, &s, &e) && s == 2 && e == 4);
    CHECK(!F("ab", 0, "abc", 0, &s, &e));
    CHECK(!F("ab", 0, "", 0, &s, &e));
    // a wrapped search finds the match under the cursor, too
    CHECK(F("xay", 3, "xay", NP_FIND_WRAP, &s, &e) && s == 0);
}

static void test_replace_all(void)
{
    size_t n;
    char *r = np_replace_all("aXbXc", "X", "YY", 0, &n);
    CHECK(strcmp(r, "aYYbYYc") == 0 && n == 2);
    free(r);
    r = np_replace_all("aXbxc", "x", "", 0, &n);
    CHECK(strcmp(r, "abc") == 0 && n == 2);
    free(r);
    r = np_replace_all("aXbxc", "x", "", NP_FIND_CASE, &n);
    CHECK(strcmp(r, "aXbc") == 0 && n == 1);
    free(r);
    r = np_replace_all("cat concat", "cat", "dog", NP_FIND_WORD, &n);
    CHECK(strcmp(r, "dog concat") == 0 && n == 1);
    free(r);
    r = np_replace_all("abc", "z", "q", 0, &n);
    CHECK(strcmp(r, "abc") == 0 && n == 0);
    free(r);
    r = np_replace_all("a a", "a", "aa", NP_FIND_UP | NP_FIND_WRAP, &n);
    CHECK(strcmp(r, "aa aa") == 0 && n == 2);
    free(r);
}

static void test_time_date(void)
{
    char buf[20];
    setenv("TZ", "UTC", 1);
    tzset();
    np_time_date(buf, sizeof buf, 1700000000);   // 2023-11-14 22:13:20 UTC
    CHECK(strcmp(buf, "22:13 2023-11-14") == 0);
}

int main(void)
{
    test_find();
    test_replace_all();
    test_time_date();
    test_check();
    test_crlf();
    test_position();
    test_title();
    test_file();
    printf("test_notepad: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
