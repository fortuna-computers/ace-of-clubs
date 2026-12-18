// Host test for gopher_text.c (the terminal client's display helpers).
#include <stdio.h>
#include <string.h>

#include "gopher_text.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define STREQ(a, b) do { const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_) == 0) passed++; else { failed++; printf("FAIL line %d: \"%s\" != \"%s\"\n", __LINE__, a_, b_); } } while (0)

static void test_wrap(void)
{
    const char *line = "0123456789";
    CHECK(gopher_wrap_next(line, 0, 4) == 4);
    CHECK(gopher_wrap_next(line, 4, 4) == 8);
    CHECK(gopher_wrap_next(line, 8, 4) == 10);       // the last row reaches strlen
    CHECK(gopher_wrap_next(line, 0, 80) == 10);
    CHECK(gopher_wrap_next("", 0, 40) == 0);
    CHECK(gopher_wrap_next(line, 0, 0) == 1);        // never stuck

    const char *u = "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9";   // five e-acute, 10 bytes
    CHECK(gopher_wrap_next(u, 0, 2) == 4);           // not split inside a character
    CHECK(gopher_wrap_next(u, 4, 2) == 8);
    CHECK(gopher_wrap_next(u, 8, 2) == 10);
    CHECK(gopher_chars(u) == 5);
    CHECK(gopher_clip(u, 3) == 6);
    CHECK(gopher_clip("abc", 10) == 3);

    // wrap an 200-character line at 80 and at 40
    char longline[201];
    memset(longline, 'x', 200);
    longline[200] = '\0';
    int rows = 0;
    for (size_t off = 0;; rows++) {
        size_t next = gopher_wrap_next(longline, off, 80);
        if (next >= 200) {
            rows++;
            break;
        }
        off = next;
    }
    CHECK(rows == 3);
    rows = 0;
    for (size_t off = 0;; rows++) {
        size_t next = gopher_wrap_next(longline, off, 40);
        if (next >= 200) {
            rows++;
            break;
        }
        off = next;
    }
    CHECK(rows == 5);

    STREQ(gopher_tail("abcdef", 3), "def");
    STREQ(gopher_tail("abc", 3), "abc");
    STREQ(gopher_tail(u, 2), "\xc3\xa9\xc3\xa9");
    CHECK(gopher_find("Hello World", "o w"));
    CHECK(gopher_find("Hello", "HELLO"));
    CHECK(!gopher_find("Hello", "helloo"));
    CHECK(!gopher_find("", "a"));
    CHECK(gopher_find("abc", ""));
}

int main(void)
{
    test_wrap();
    printf("gopher text: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
