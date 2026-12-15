// Host test for gopher_url.c, gopher_menu.c and gopher_hist.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gopher_hist.h"
#include "gopher_menu.h"
#include "gopher_url.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define STREQ(a, b) do { const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_) == 0) passed++; else { failed++; printf("FAIL line %d: \"%s\" != \"%s\"\n", __LINE__, a_, b_); } } while (0)

static int parse(const char *s, gopher_url_t *u)
{
    const char *err;
    return gopher_url_parse(s, u, &err);
}

static const char *perr(const char *s)
{
    gopher_url_t u;
    const char *err = "";
    gopher_url_parse(s, &u, &err);
    return err;
}

static const char *fmt(const gopher_url_t *u)
{
    static char buf[GOPHER_URL_MAX];
    gopher_url_format(u, buf, sizeof buf);
    return buf;
}

static void test_url(void)
{
    gopher_url_t u;
    CHECK(parse("gopher://sdf.org:7070/1/users/x", &u) == 0);
    STREQ(u.host, "sdf.org");
    CHECK(u.port == 7070 && u.type == '1');
    STREQ(u.selector, "/users/x");
    CHECK(!u.has_query);

    CHECK(parse("gopher://sdf.org", &u) == 0 && u.port == 70 && u.type == '1' && u.selector[0] == '\0');
    CHECK(parse("gopher://sdf.org/", &u) == 0 && u.type == '1' && u.selector[0] == '\0');
    CHECK(parse("sdf.org", &u) == 0 && u.port == 70 && u.type == '1');
    CHECK(parse("sdf.org/1/users", &u) == 0 && u.type == '1');
    STREQ(u.selector, "/users");
    CHECK(parse("sdf.org:71/0/a.txt", &u) == 0 && u.port == 71 && u.type == '0');
    STREQ(u.selector, "/a.txt");
    CHECK(parse("GOPHER://h/0", &u) == 0 && u.type == '0' && u.selector[0] == '\0');
    CHECK(parse("gopher://[::1]:7000/1x", &u) == 0);
    STREQ(u.host, "::1");
    CHECK(u.port == 7000);
    STREQ(fmt(&u), "gopher://[::1]:7000/1x");

    // percent-decoding, and a tab: what follows is the query
    CHECK(parse("gopher://h/7/s%20x%09hello%20world", &u) == 0 && u.type == '7');
    STREQ(u.selector, "/s x");
    CHECK(u.has_query);
    STREQ(u.query, "hello world");
    STREQ(fmt(&u), "gopher://h/7/s%20x%09hello%20world");
    CHECK(parse("gopher://h/7/s%09", &u) == 0 && u.has_query && u.query[0] == '\0');
    CHECK(parse("gopher://h/1%zz", &u) == -1);
    CHECK(parse("gopher://h/1%4", &u) == -1);

    // errors
    STREQ(perr("gopher://h:0/"), "bad port");
    STREQ(perr("gopher://h:70000/"), "bad port");
    STREQ(perr("gopher://h:abc/"), "bad port");
    STREQ(perr("gopher://h:/"), "bad port");
    STREQ(perr("gopher://h:80x/"), "bad port");
    STREQ(perr("http://h/"), "not a gopher URL");
    STREQ(perr("gopher:///1"), "no host");
    STREQ(perr(""), "no host");
    STREQ(perr("gopher://[::1/"), "no host");

    // formatting
    CHECK(parse("gopher://h/1", &u) == 0);
    STREQ(fmt(&u), "gopher://h/");
    CHECK(parse("gopher://h:70/0/a%25b%0D%0A", &u) == 0);
    STREQ(u.selector, "/a%b\r\n");
    STREQ(fmt(&u), "gopher://h/0/a%25b%0D%0A");
    gopher_url_t again;
    CHECK(parse(fmt(&u), &again) == 0 && strcmp(again.selector, u.selector) == 0);

    char small[10];
    CHECK(gopher_url_format(&u, small, sizeof small) == 9 && strlen(small) == 9);

    char longurl[GOPHER_URL_MAX + 100];
    strcpy(longurl, "gopher://h/0");
    memset(longurl + 12, 'a', 1100);
    longurl[12 + 1100] = '\0';
    STREQ(perr(longurl), "too long");
}

static gopher_page_t *page(gopher_parse_t how, const char *s, int truncated)
{
    gopher_page_t *p = gopher_page_parse(how, s, strlen(s), truncated);
    if (p == NULL) {
        printf("parse failed\n");
        exit(1);
    }
    return p;
}

static void test_menu(void)
{
    gopher_page_t *p = page(GOPHER_PARSE_MENU,
        "iWelcome\t\terror.host\t1\r\n"
        "0About us\t/about.txt\th.org\t70\r\n"
        "1Docs\t/docs\th.org\t7070\t+\r\n"
        "7Search\t/q\th.org\t70\r\n"
        "no tabs here\r\n"
        "9Broken\t/x\r\n"
        "3Not found\t\terror.host\t1\r\n"
        ".\r\n"
        "1After the dot\t/z\th.org\t70\r\n", 0);
    CHECK(p->n == 7);
    CHECK(p->lines[0].type == 'i');
    STREQ(gopher_text(p, 0), "Welcome");
    CHECK(!gopher_selectable(p, 0));
    CHECK(p->lines[1].type == '0' && gopher_selectable(p, 1));
    STREQ(gopher_text(p, 1), "About us");
    gopher_url_t u;
    gopher_line_url(p, 1, &u);
    STREQ(fmt(&u), "gopher://h.org/0/about.txt");
    gopher_line_url(p, 2, &u);
    CHECK(u.port == 7070 && u.type == '1');          // the Gopher+ field is ignored
    CHECK(gopher_selectable(p, 3));
    CHECK(p->lines[4].type == 'i');
    STREQ(gopher_text(p, 4), "no tabs here");
    CHECK(p->lines[5].type == 'i');                   // an item without a host
    STREQ(gopher_text(p, 5), "Broken");
    CHECK(p->lines[6].type == '3' && !gopher_selectable(p, 6));

    char line[200];
    gopher_menu_line(p, 0, line, sizeof line);
    STREQ(line, "       Welcome");
    gopher_menu_line(p, 1, line, sizeof line);
    STREQ(line, "[TXT] About us\tgopher://h.org/0/about.txt");
    gopher_menu_line(p, 2, line, sizeof line);
    STREQ(line, "[DIR] Docs\tgopher://h.org:7070/1/docs");
    gopher_menu_line(p, 6, line, sizeof line);
    STREQ(line, "[ERR] Not found");
    CHECK(!p->truncated);
    CHECK(gopher_page_bytes(p) > p->size);
    gopher_page_free(p);

    // LF only, a last line with no ending
    p = page(GOPHER_PARSE_MENU, "iA\t\th\t1\niB\t\th\t1\n0T\t/t\th\t70", 1);
    CHECK(p->n == 3 && p->truncated);
    STREQ(gopher_text(p, 1), "B");
    CHECK(gopher_selectable(p, 2));
    gopher_page_free(p);

    p = page(GOPHER_PARSE_MENU, "", 0);
    CHECK(p->n == 0);
    gopher_page_free(p);

    // a bad port falls back to 70; control bytes are dropped from the text
    p = page(GOPHER_PARSE_MENU, "1\033[31mx\t/s\th\tabc\n", 0);
    STREQ(gopher_text(p, 0), "[31mx");
    CHECK(p->lines[0].port == 70);
    gopher_page_free(p);
}

static void test_types(void)
{
    char l[8];
    static const struct { char t; const char *label; gopher_action_t a; } want[] = {
        { '1', "[DIR]", GOPHER_ACT_MENU }, { '0', "[TXT]", GOPHER_ACT_TEXT }, { '7', "[ ? ]", GOPHER_ACT_SEARCH },
        { 'h', "[WWW]", GOPHER_ACT_WWW }, { '3', "[ERR]", GOPHER_ACT_NONE }, { 'i', "      ", GOPHER_ACT_NONE },
        { '9', "[BIN]", GOPHER_ACT_BINARY }, { '5', "[BIN]", GOPHER_ACT_BINARY }, { 'd', "[BIN]", GOPHER_ACT_BINARY },
        { 'g', "[IMG]", GOPHER_ACT_BINARY }, { 'I', "[IMG]", GOPHER_ACT_BINARY }, { 's', "[SND]", GOPHER_ACT_BINARY },
        { '8', "[TEL]", GOPHER_ACT_TELNET }, { 'T', "[TEL]", GOPHER_ACT_TELNET }, { '2', "[CSO]", GOPHER_ACT_CSO },
        { 'x', "[ x ]", GOPHER_ACT_UNKNOWN },
    };
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        gopher_type_label(want[i].t, l);
        STREQ(l, want[i].label);
        CHECK(gopher_type_action(want[i].t) == want[i].a);
    }
    gopher_type_label('\x1b', l);   // a control byte from the server never reaches the terminal
    STREQ(l, "[ ? ]");
}

static void test_text(void)
{
    gopher_page_t *p = page(GOPHER_PARSE_TEXT, "a\tb\r\n..dots\n\x1b[2Jx\n.\nlost\n", 0);
    CHECK(p->n == 3);
    STREQ(gopher_text(p, 0), "a       b");
    STREQ(gopher_text(p, 1), ".dots");
    STREQ(gopher_text(p, 2), "[2Jx");
    CHECK(p->lines[0].type == 'i');
    gopher_page_free(p);

    p = page(GOPHER_PARSE_PLAIN, "a\tb\n", 0);
    STREQ(gopher_text(p, 0), "a\tb");
    gopher_page_free(p);

    p = page(GOPHER_PARSE_TEXT, "\n\nx\n", 0);
    CHECK(p->n == 3);
    STREQ(gopher_text(p, 0), "");
    gopher_page_free(p);

    // tab stops count characters, not bytes
    p = page(GOPHER_PARSE_TEXT, "\xc3\xa9\tz\n", 0);
    STREQ(gopher_text(p, 0), "\xc3\xa9       z");
    gopher_page_free(p);
}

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

static gopher_page_t *sized(size_t bytes)
{
    char *raw = malloc(bytes + 1);
    memset(raw, 'a', bytes);
    raw[bytes] = '\0';
    gopher_page_t *p = gopher_page_parse(GOPHER_PARSE_PLAIN, raw, bytes, 0);
    free(raw);
    return p;
}

static void test_hist(void)
{
    gopher_hist_t h;
    gopher_hist_init(&h, 1 << 20);
    gopher_url_t u;
    gopher_entry_t e;
    CHECK(gopher_hist_pop(&h, &e) == -1);
    CHECK(parse("gopher://a/1", &u) == 0);
    gopher_hist_push(&h, &u, 5, (gopher_pos_t){ 3, 40 }, sized(10));
    CHECK(parse("gopher://b/1", &u) == 0);
    gopher_hist_push(&h, &u, 7, (gopher_pos_t){ 9, 0 }, sized(10));
    CHECK(gopher_hist_pop(&h, &e) == 0);
    STREQ(e.url.host, "b");
    CHECK(e.sel == 7 && e.pos.line == 9 && e.page != NULL);
    gopher_page_free(e.page);
    CHECK(gopher_hist_pop(&h, &e) == 0);
    STREQ(e.url.host, "a");
    CHECK(e.sel == 5 && e.pos.line == 3 && e.pos.off == 40);
    gopher_page_free(e.page);
    CHECK(gopher_hist_pop(&h, &e) == -1);

    // 33 pushes drop the oldest
    for (int i = 0; i < 33; i++) {
        snprintf(u.host, sizeof u.host, "h%d", i);
        gopher_hist_push(&h, &u, i, (gopher_pos_t){ 0, 0 }, sized(10));
    }
    CHECK(h.n == GOPHER_HIST_MAX);
    CHECK(h.e[0].sel == 1);
    gopher_hist_clear(&h);
    CHECK(h.n == 0);

    // over the memory cap the oldest pages lose their content, not their place
    gopher_hist_init(&h, 5000);
    for (int i = 0; i < 4; i++) {
        snprintf(u.host, sizeof u.host, "m%d", i);
        gopher_hist_push(&h, &u, i + 10, (gopher_pos_t){ i, 8 }, sized(2000));
    }
    CHECK(h.n == 4);
    CHECK(h.e[0].page == NULL && h.e[1].page == NULL);
    CHECK(h.e[3].page != NULL);
    CHECK(h.e[0].sel == 10 && h.e[0].pos.line == 0 && h.e[0].pos.off == 8);
    STREQ(h.e[1].url.host, "m1");
    gopher_hist_clear(&h);
}

int main(void)
{
    test_url();
    test_menu();
    test_types();
    test_text();
    test_wrap();
    test_hist();
    printf("gopher: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
