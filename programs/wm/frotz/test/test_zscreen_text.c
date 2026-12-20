#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zscreen_text.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static const zs_pen PLAIN = { 0, ZS_DEFAULT, ZS_DEFAULT };

static void put(zt *t, const char *s)
{
    zt_print(t, s, strlen(s), PLAIN);
}

// Line i's text, spans joined, into a static buffer.
static const char *line(const zt *t, int i)
{
    static char buf[4096];
    zt_span sp[32];
    int n = zt_line(t, i, sp, 32);
    buf[0] = '\0';
    for (int k = 0; k < n && k < 32; k++)
        strncat(buf, sp[k].text, sp[k].len);
    return buf;
}

// All lines joined with '|'.
static const char *all(const zt *t)
{
    static char buf[65536];
    buf[0] = '\0';
    for (int i = 0; i < zt_lines(t); i++) {
        if (i)
            strcat(buf, "|");
        strcat(buf, line(t, i));
    }
    return buf;
}

static void test_wrap(void)
{
    zt *t = zt_new(10, 100);
    put(t, "hello brave new world");
    CHECK(!strcmp(all(t), "hello|brave new|world"));    // spaces at a break are not shown
    zt_free(t);

    t = zt_new(5, 100);
    put(t, "abcdefghijkl");                  // no space: breaks at the character
    CHECK(!strcmp(all(t), "abcde|fghij|kl"));
    zt_free(t);

    t = zt_new(5, 100);
    put(t, "abc defghijk");                  // a word longer than the line starts a line, then breaks
    CHECK(!strcmp(all(t), "abc|defgh|ijk"));
    zt_free(t);

    t = zt_new(5, 100);
    put(t, "12345 678");                     // a space exactly at the break
    CHECK(!strcmp(all(t), "12345|678"));
    zt_free(t);

    t = zt_new(5, 100);
    put(t, "12345 ");                        // a trailing space makes no empty line
    CHECK(zt_lines(t) == 1);
    zt_free(t);
}

static void test_paragraphs(void)
{
    zt *t = zt_new(10, 100);
    put(t, "one\ntwo\n\nfour");
    CHECK(!strcmp(all(t), "one|two||four"));
    put(t, " more");                         // continues the open paragraph
    CHECK(!strcmp(all(t), "one|two||four more"));
    put(t, "\n");
    CHECK(zt_lines(t) == 5);                 // the open (empty) line counts
    CHECK(!strcmp(line(t, 4), ""));
    CHECK(zt_line(t, 4, (zt_span[1]){ 0 }, 1) == 0);
    CHECK(zt_line(t, 99, (zt_span[1]){ 0 }, 1) == 0 && zt_line(t, -1, (zt_span[1]){ 0 }, 1) == 0);
    zt_free(t);
}

static void test_utf8(void)
{
    zt *t = zt_new(3, 100);
    put(t, "\xc3\xa1\xc3\xa9\xc3\xad\xc3\xb3\xc3\xba");   // five two-byte characters
    CHECK(zt_lines(t) == 2);
    CHECK(!strcmp(line(t, 0), "\xc3\xa1\xc3\xa9\xc3\xad"));
    CHECK(!strcmp(line(t, 1), "\xc3\xb3\xc3\xba"));
    zt_free(t);

    t = zt_new(2, 100);
    zt_print(t, "a\xc3", 2, PLAIN);                       // a stray lead byte: kept, one cell
    CHECK(zt_lines(t) == 1);
    zt_free(t);

    int len;
    CHECK(zt_utf8_decode("\xe2\x82\xac", 3, &len) == 0x20AC && len == 3);
    CHECK(zt_utf8_decode("\xe2\x82", 2, &len) == 0xE2 && len == 1);   // cut short
    char b[5];
    CHECK(zt_utf8_encode(0x20AC, b) == 3 && !strcmp(b, "\xe2\x82\xac"));
    CHECK(zt_utf8_encode('x', b) == 1 && !strcmp(b, "x"));
}

static void test_pens(void)
{
    zt *t = zt_new(8, 100);
    zs_pen bold = { ZS_BOLD, ZS_DEFAULT, ZS_DEFAULT };
    zs_pen red = { 0, 4, ZS_DEFAULT };
    zt_print(t, "ab cd ", 6, PLAIN);
    zt_print(t, "efgh ", 5, bold);
    zt_print(t, "ij", 2, red);
    CHECK(!strcmp(all(t), "ab cd|efgh ij"));
    // the pens survive the wrap: find the bold span and the red span
    zt_span sp[8];
    int found_bold = 0, found_red = 0;
    for (int i = 0; i < zt_lines(t); i++) {
        int n = zt_line(t, i, sp, 8);
        for (int k = 0; k < n; k++) {
            if (sp[k].pen.style == ZS_BOLD && !strncmp(sp[k].text, "efgh", 4))
                found_bold = 1;
            if (sp[k].pen.fg == 4 && !strncmp(sp[k].text, "ij", 2))
                found_red = 1;
        }
    }
    CHECK(found_bold && found_red);
    zt_free(t);

    // columns of the spans
    t = zt_new(20, 100);
    zt_print(t, "abc", 3, PLAIN);
    zt_print(t, "def", 3, bold);
    int n = zt_line(t, 0, sp, 8);
    CHECK(n == 2 && sp[0].col == 0 && sp[1].col == 3 && sp[1].len == 3);
    CHECK(zt_line(t, 0, sp, 1) == 2);        // more spans than room: the count is still right
    zt_free(t);
}

static void test_rewrap(void)
{
    const char *story = "the quick brown fox jumps over the lazy dog and keeps running far away";
    zt *t = zt_new(30, 100);
    put(t, story);
    put(t, "\nsecond paragraph here\n");
    char before[1024];
    snprintf(before, sizeof before, "%s", all(t));
    zt_set_cols(t, 12);
    int narrow = zt_lines(t);
    CHECK(narrow > 6);
    zt_set_cols(t, 30);
    CHECK(!strcmp(all(t), before));          // back to the same lines
    zt_set_cols(t, 80);
    CHECK(zt_lines(t) == 3);                 // two paragraphs and the open line
    // the same words in the same order, whatever the width
    zt_set_cols(t, 7);
    char joined[1024] = "";
    for (int i = 0; i < zt_lines(t); i++) {
        if (i && strcmp(line(t, i), ""))
            strcat(joined, " ");
        strcat(joined, line(t, i));
    }
    CHECK(strstr(joined, "quick") != NULL && strstr(joined, "second") != NULL);
    zt_free(t);
}

static void test_cap(void)
{
    zt *t = zt_new(10, 5);
    for (int i = 0; i < 4; i++)
        put(t, "x\n");                       // four lines and the open one: 5
    CHECK(zt_lines(t) == 5 && zt_take_dropped(t) == 0);
    put(t, "y\n");                           // 6 > 5: the oldest paragraph goes
    CHECK(zt_lines(t) == 5);
    CHECK(zt_take_dropped(t) == 1 && zt_take_dropped(t) == 0);
    zt_free(t);

    // whole paragraphs only: a paragraph of 3 lines drops as one
    t = zt_new(4, 6);
    put(t, "aaaa bbbb cccc\n");             // 3 lines
    put(t, "d\ne\nf\n");                     // 3 more, plus the open line: 7 > 6
    CHECK(zt_lines(t) == 4);
    CHECK(zt_take_dropped(t) == 3);
    CHECK(!strcmp(line(t, 0), "d"));
    zt_free(t);

    // one paragraph over the cap keeps its last lines
    t = zt_new(4, 3);
    put(t, "aaaa bbbb cccc dddd eeee");
    CHECK(zt_lines(t) == 3);
    CHECK(!strcmp(all(t), "cccc|dddd|eeee"));
    CHECK(zt_take_dropped(t) == 2);
    put(t, " ffff");
    CHECK(!strcmp(all(t), "dddd|eeee|ffff"));
    zt_free(t);

    // a real size
    t = zt_new(80, ZT_HISTORY);
    for (int i = 0; i < 3000; i++) {
        char s[32];
        snprintf(s, sizeof s, "line %d\n", i);
        put(t, s);
    }
    CHECK(zt_lines(t) == ZT_HISTORY);
    CHECK(!strcmp(line(t, ZT_HISTORY - 2), "line 2999"));
    zt_free(t);
}

static void test_clear(void)
{
    zt *t = zt_new(10, 100);
    put(t, "old one\nold two\nhalf");
    CHECK(zt_mark(t) == 0);
    zt_clear(t);
    CHECK(zt_mark(t) == 3);                  // the open line ended: three old lines
    CHECK(zt_lines(t) == 4);                 // history kept, one fresh line
    CHECK(!strcmp(line(t, 0), "old one") && !strcmp(line(t, 3), ""));
    put(t, "new");
    CHECK(!strcmp(line(t, 3), "new"));
    zt_clear(t);
    zt_clear(t);                             // clear on an empty screen adds nothing
    CHECK(zt_mark(t) == 4 && zt_lines(t) == 5);
    zt_free(t);

    // the mark follows the cap
    t = zt_new(10, 4);
    put(t, "a\nb\n");
    zt_clear(t);
    put(t, "c\nd\ne\n");
    CHECK(zt_mark(t) == 0 && zt_lines(t) == 4);     // a\nb\n and the cleared screen's c d e fall to the cap
    CHECK(!strcmp(all(t), "c|d|e|"));
    zt_free(t);
}

static void test_tail(void)
{
    zt *t = zt_new(10, 100);
    put(t, "> ");
    int l, c;
    CHECK(!zt_caret(t, &l, &c));
    zt_set_tail(t, "look", 4, PLAIN);
    CHECK(!strcmp(all(t), "> look"));
    CHECK(zt_caret(t, &l, &c) && l == 0 && c == 6);
    zt_set_tail(t, "look at the door", 4, PLAIN);
    CHECK(zt_lines(t) == 2);
    CHECK(zt_caret(t, &l, &c) && l == 0 && c == 6);
    zt_set_tail(t, "look at the door", 16, PLAIN);
    CHECK(zt_caret(t, &l, &c) && l == 1 && c == 8);
    zt_set_tail(t, "", 0, PLAIN);              // an empty line: no text, but the caret is at the end
    CHECK(!strcmp(all(t), "> ") && zt_caret(t, &l, &c) && l == 0 && c == 2);
    zt_set_tail(t, NULL, 0, PLAIN);            // not reading
    CHECK(!strcmp(all(t), "> ") && !zt_caret(t, &l, &c));
    zt_set_tail(t, "go", 2, PLAIN);
    put(t, "\n");                            // text printed ends the old line; the tail follows the new end
    CHECK(!strcmp(all(t), "> |go"));
    zt_set_tail(t, NULL, 0, PLAIN);
    zt_free(t);

    // a full line: the caret stays inside
    t = zt_new(4, 100);
    zt_set_tail(t, "abcd", 4, PLAIN);
    CHECK(zt_caret(t, &l, &c) && l == 0 && c == 3);
    zt_free(t);
}

static void test_edges(void)
{
    zt *t = zt_new(1, 100);                  // width 1
    put(t, "ab cd");
    CHECK(zt_lines(t) >= 4);
    zt_set_cols(t, 0);                       // raised to 1
    zt_print(t, "", 0, PLAIN);
    zt_clear(t);
    zt_set_tail(t, "x", 1, PLAIN);
    zt_free(t);
    zt_free(NULL);

    t = zt_new(10, 100);
    put(t, "");
    CHECK(zt_lines(t) == 1 && zt_line(t, 0, (zt_span[1]){ 0 }, 1) == 0);
    zt_free(t);
}

static void test_grid(void)
{
    zg *g = zg_new(2, 6);
    CHECK(zg_rows(g) == 2 && zg_cols(g) == 6);
    zs_pen rev = { ZS_REVERSE, ZS_DEFAULT, ZS_DEFAULT };
    CHECK(zg_put(g, 0, 1, "ab\xc3\xa9", rev));
    CHECK(zg_cell_at(g, 0, 1)->ch == 'a' && zg_cell_at(g, 0, 3)->ch == 0xE9);
    CHECK(zg_cell_at(g, 0, 3)->pen.style == ZS_REVERSE && zg_cell_at(g, 0, 4)->ch == ' ');
    CHECK(zg_put(g, 1, 4, "wxyz", PLAIN));   // clipped at the edge
    CHECK(zg_cell_at(g, 1, 5)->ch == 'x' && zg_cell_at(g, 1, 6) == NULL);
    CHECK(!zg_put(g, 2, 0, "x", PLAIN) && !zg_put(g, 0, -1, "x", PLAIN) && !zg_put(g, 0, 6, "x", PLAIN));
    zg_resize(g, 3, 4);                      // what overlaps stays
    CHECK(zg_cell_at(g, 0, 1)->ch == 'a' && zg_cell_at(g, 2, 3)->ch == ' ' && zg_cell_at(g, 1, 4) == NULL);
    zg_resize(g, 0, 0);
    CHECK(zg_cell_at(g, 0, 0) == NULL);
    zg_resize(g, 2, 2);
    zg_clear(g, rev);
    CHECK(zg_cell_at(g, 1, 1)->ch == ' ' && zg_cell_at(g, 1, 1)->pen.style == ZS_REVERSE);
    zg_free(g);
    zg_free(NULL);
}

static void test_selection(void)
{
    zt *t = zt_new(10, 100);
    zt_print(t, "alpha beta gamma\nsecond", 23, PLAIN);   // "alpha beta" / "gamma" / "second"
    zt_pos a, b, w0, w1;
    CHECK(zt_hit(t, 0, 0, &a) && a.para == 0 && a.off == 0);
    CHECK(zt_hit(t, 0, 4, &b) && b.off == 4);
    CHECK(zt_hit(t, 0, 99, &b) && b.off == 10);          // past the end: the line's end
    CHECK(zt_hit(t, 1, 2, &b) && b.para == 0 && b.off == 13);   // wrapped line starts at 11
    CHECK(zt_hit(t, 2, 3, &b) && b.para == 1 && b.off == 3);
    CHECK(!zt_hit(t, 3, 0, &b) && !zt_hit(t, -1, 0, &b));
    // Word: double click on "beta" and on a space.
    zt_hit(t, 0, 7, &a);
    zt_word(t, a, &w0, &w1);
    CHECK(w0.off == 6 && w1.off == 10);
    zt_hit(t, 0, 5, &a);
    zt_word(t, a, &w0, &w1);
    CHECK(w0.off == 5 && w1.off == 6);
    // Range across a wrap and a paragraph.
    zt_hit(t, 0, 6, &a);
    zt_hit(t, 2, 3, &b);
    zt_sel_set(t, b, a);                                  // either order
    CHECK(zt_sel_active(t));
    char *s = zt_sel_text(t);
    CHECK(s && strcmp(s, "beta gamma\nsec") == 0);
    free(s);
    int c0, c1;
    CHECK(zt_sel_cols(t, 0, &c0, &c1) && c0 == 6 && c1 == 10);
    CHECK(zt_sel_cols(t, 1, &c0, &c1) && c0 == 0 && c1 == 5);
    CHECK(zt_sel_cols(t, 2, &c0, &c1) && c0 == 0 && c1 == 3);
    // The selection stays on its words through a rewrap.
    zt_set_cols(t, 5);
    s = zt_sel_text(t);
    CHECK(s && strcmp(s, "beta gamma\nsec") == 0);
    free(s);
    CHECK(zt_sel_cols(t, 1, &c0, &c1) && c0 == 0 && c1 == 4);   // "beta" is line 1 now
    zt_set_cols(t, 10);
    // An empty range clears; so does text appended to the open paragraph it reaches.
    zt_sel_set(t, a, a);
    CHECK(!zt_sel_active(t) && zt_sel_text(t) == NULL);
    zt_sel_set(t, a, b);
    zt_print(t, "!", 1, PLAIN);
    CHECK(!zt_sel_active(t));
    // A selection that ends in a closed paragraph survives new text.
    zt_print(t, "\nthird", 6, PLAIN);
    zt_hit(t, 0, 0, &a);
    zt_hit(t, 0, 5, &b);
    zt_sel_set(t, a, b);
    zt_print(t, " more", 5, PLAIN);
    s = zt_sel_text(t);
    CHECK(s && strcmp(s, "alpha") == 0);
    free(s);
    // The typed line is not selectable.
    zt_set_tail(t, "look", 4, PLAIN);
    zt_hit(t, zt_lines(t) - 1, 99, &b);
    CHECK(b.off == 10);                                   // "third more" ends where the tail starts
    zt_free(t);

    // Dropped with its paragraph by the cap.
    t = zt_new(10, 3);
    zt_print(t, "one\ntwo\nthree\n", 14, PLAIN);
    zt_hit(t, zt_lines(t) - 3, 0, &a);
    zt_hit(t, zt_lines(t) - 3, 3, &b);
    zt_sel_set(t, a, b);
    CHECK(zt_sel_active(t));
    zt_print(t, "four\nfive\n", 10, PLAIN);
    CHECK(!zt_sel_active(t));
    zt_free(t);
}

// The signatures decide which rows repaint (18.9.2): one key changes one row.
static void test_sig(void)
{
    zt *t = zt_new(10, 100);
    put(t, "one\ntwo\n> ");
    zt_set_tail(t, "ab", 2, PLAIN);
    int n = zt_lines(t);
    uint32_t before[8];
    for (int i = 0; i < n; i++)
        before[i] = zt_line_sig(t, i);
    zt_set_tail(t, "abc", 3, PLAIN);                // a key: only the input line differs
    int changed = 0;
    for (int i = 0; i < n; i++)
        changed += before[i] != zt_line_sig(t, i);
    CHECK(zt_lines(t) == n && changed == 1 && before[n - 1] != zt_line_sig(t, n - 1));
    uint32_t at3 = zt_line_sig(t, n - 1);
    zt_set_tail(t, "abc", 1, PLAIN);                // the caret moves: the same row differs
    CHECK(zt_line_sig(t, n - 1) != at3 && zt_line_sig(t, 0) == before[0]);
    zt_pos a, b;                                    // selecting "two": that row, no other
    CHECK(zt_hit(t, 1, 0, &a) && zt_hit(t, 1, 3, &b));
    uint32_t l0 = zt_line_sig(t, 0), l1 = zt_line_sig(t, 1);
    zt_sel_set(t, a, b);
    CHECK(zt_line_sig(t, 0) == l0 && zt_line_sig(t, 1) != l1);
    zt_sel_clear(t);
    CHECK(zt_line_sig(t, 1) == l1);
    CHECK(zt_line_sig(t, 99) == zt_line_sig(t, 98));   // missing lines look empty
    zt_free(t);
}

int main(void)
{
    test_wrap();
    test_paragraphs();
    test_utf8();
    test_pens();
    test_rewrap();
    test_cap();
    test_clear();
    test_tail();
    test_edges();
    test_grid();
    test_selection();
    test_sig();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
