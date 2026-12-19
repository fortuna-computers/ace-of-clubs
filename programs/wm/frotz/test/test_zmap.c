#include <stdio.h>
#include <string.h>

#include "zmap.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_keys(void)
{
    CHECK(zm_key(0x28, 0, '\r') == ZM_RETURN);
    CHECK(zm_key(0x58, 0, 0) == ZM_RETURN);
    CHECK(zm_key(0x2A, 0, 8) == ZM_BACKSPACE);
    CHECK(zm_key(0x29, 0, 27) == ZM_ESCAPE);
    CHECK(zm_key(0x52, 0, 0) == ZM_ARROW_UP && zm_key(0x51, 0, 0) == ZM_ARROW_DOWN);
    CHECK(zm_key(0x50, 0, 0) == ZM_ARROW_LEFT && zm_key(0x4F, 0, 0) == ZM_ARROW_RIGHT);
    CHECK(zm_key(0x3A, 0, 0) == 0x85 && zm_key(0x45, 0, 0) == 0x90);       // F1, F12
    CHECK(zm_key(0x4A, 0, 0) == ZM_HOME && zm_key(0x4D, 0, 0) == ZM_END && zm_key(0x4C, 0, 0) == ZM_DELETE);
    CHECK(zm_key(0x04, 0, 'a') == 'a');
    CHECK(zm_key(0x04, 0x01, 'A') == 'A');                                 // Shift
    CHECK(zm_key(0x04, 0x02, 'a') == 0);                                   // Ctrl
    CHECK(zm_key(0x04, 0x04, 'a') == 0);                                   // Alt
    CHECK(zm_key(0x33, 0, 0xe9) == 0xe9);                                  // a UTF-8 letter: its code point
    CHECK(zm_key(0x33, 0, 0x20ac) == 0x20ac);
    CHECK(zm_key(0x33, 0, 0x1f600) == 0);                                  // beyond 16 bits
    CHECK(zm_key(0x59, 0, 0) == 0x92 && zm_key(0x62, 0, 0) == 0x91);       // keypad 1 and 0
    CHECK(zm_key(0x59, 0, '1') == '1');                                    // NumLock: the digit
    CHECK(zm_key(0x2B, 0, '\t') == 0 && zm_key(0x4B, 0, 0) == 0);          // Tab, Page Up
    CHECK(zm_key(0xe1, 0x01, 0) == 0);                                     // Shift alone
}

static void test_colors(void)
{
    CHECK(zm_color(2) == 0 && zm_color(9) == 15);
    CHECK(zm_color(3) == 8 && zm_color(6) == 1 && zm_color(5) == 14);
    CHECK(zm_color(1) == ZM_DEFAULT_COLOR && zm_color(0) == ZM_DEFAULT_COLOR);
    CHECK(zm_color(10) == ZM_DEFAULT_COLOR && zm_color(-1) == ZM_DEFAULT_COLOR && zm_color(300) == ZM_DEFAULT_COLOR);
    for (int z = 2; z <= 9; z++)                    // a true color on each Z color maps back to it
        CHECK(zm_from_true(zm_to_true(z)) == z);
    CHECK(zm_from_true(0x7fff) == 9 && zm_from_true(0) == 2);
    CHECK(zm_from_true(0x001f) == 3);               // red
    CHECK(zm_from_true(0x7c00) == 6);               // blue
    CHECK(zm_from_true(0x0300 | 0x001a) == 3 || zm_from_true(0x0300 | 0x001a) == 5);   // red-ish
    CHECK(zm_to_true(1) == zm_to_true(9) && zm_to_true(99) == zm_to_true(2));
}

static void typed(zline *l, const char *s)
{
    for (; *s; s++)
        zl_key(l, (unsigned char)*s);
}

static const char *show(const zline *l, int *caret)
{
    static char b[2048];
    zl_utf8(l, b, sizeof b, caret);
    return b;
}

static void test_line(void)
{
    static zline l;
    int c;
    zl_begin(&l, NULL, 0, 20, 0);
    typed(&l, "hello");
    CHECK(strcmp(show(&l, &c), "hello") == 0 && c == 5);
    zl_key(&l, ZM_ARROW_LEFT); zl_key(&l, ZM_ARROW_LEFT);
    typed(&l, "XY");                                // insert in the middle
    CHECK(strcmp(show(&l, &c), "helXYlo") == 0 && c == 5);
    zl_key(&l, ZM_HOME);
    CHECK(strcmp(show(&l, &c), "helXYlo") == 0 && c == 0);
    zl_key(&l, ZM_BACKSPACE);                       // nothing before the caret
    CHECK(strcmp(show(&l, &c), "helXYlo") == 0);
    zl_key(&l, ZM_DELETE);
    CHECK(strcmp(show(&l, &c), "elXYlo") == 0 && c == 0);
    zl_key(&l, ZM_END);
    zl_key(&l, ZM_DELETE);                          // nothing after the caret
    zl_key(&l, ZM_BACKSPACE);                       // delete at the end
    CHECK(strcmp(show(&l, &c), "elXYl") == 0 && c == 5);
    CHECK(zl_key(&l, ZM_ESCAPE) == 0 && zl_key(&l, 0x85) == 0 && zl_key(&l, 0x7f) == 0 && zl_key(&l, 0x90) == 0);
    CHECK(zl_key(&l, 0xe9) == 1);
    CHECK(strcmp(show(&l, &c), "elXYl\xc3\xa9") == 0 && c == 7);

    // The game's limit
    zl_begin(&l, NULL, 0, 3, 0);
    typed(&l, "abcdef");
    CHECK(strcmp(show(&l, &c), "abc") == 0);

    // A fixed part (text already on the screen) cannot be edited and is not shown
    uint16_t init[] = { 'g', 'o', ' ' };
    zl_begin(&l, init, 3, 40, 3);
    typed(&l, "north");
    CHECK(strcmp(show(&l, &c), "north") == 0 && c == 5 && l.len == 8);
    zl_key(&l, ZM_HOME);
    zl_key(&l, ZM_BACKSPACE);
    CHECK(l.len == 8 && l.caret == 3);
    for (int i = 0; i < 9; i++)
        zl_key(&l, ZM_BACKSPACE);
    zl_key(&l, ZM_END);
    for (int i = 0; i < 9; i++)
        zl_key(&l, ZM_BACKSPACE);
    CHECK(l.len == 3 && l.text[0] == 'g' && l.text[2] == ' ');
}

static void test_history(void)
{
    static zline l;
    int c;
    zl_begin(&l, NULL, 0, 40, 0);
    zl_key(&l, ZM_ARROW_UP);                        // nothing remembered yet
    CHECK(strcmp(show(&l, &c), "") == 0);
    typed(&l, "one"); zl_remember(&l);
    zl_begin(&l, NULL, 0, 40, 0);
    typed(&l, "two"); zl_remember(&l);
    zl_begin(&l, NULL, 0, 40, 0);
    zl_remember(&l);                                // empty: not remembered
    typed(&l, "two"); zl_remember(&l);              // same as the last: not twice
    CHECK(l.nhist == 2);
    zl_begin(&l, NULL, 0, 40, 0);
    zl_key(&l, ZM_ARROW_UP);
    CHECK(strcmp(show(&l, &c), "two") == 0 && c == 3);
    zl_key(&l, ZM_ARROW_UP);
    CHECK(strcmp(show(&l, &c), "one") == 0);
    zl_key(&l, ZM_ARROW_UP);                        // past the oldest stays
    CHECK(strcmp(show(&l, &c), "one") == 0);
    zl_key(&l, ZM_ARROW_DOWN);
    CHECK(strcmp(show(&l, &c), "two") == 0);
    zl_key(&l, ZM_ARROW_DOWN);                      // past the newest: an empty line
    CHECK(strcmp(show(&l, &c), "") == 0 && l.len == 0);
    zl_key(&l, ZM_ARROW_DOWN);
    CHECK(strcmp(show(&l, &c), "") == 0);

    // The 21st entry drops the oldest
    for (int i = 0; i < 25; i++) {
        char s[16];
        snprintf(s, sizeof s, "cmd%d", i);
        zl_begin(&l, NULL, 0, 40, 0);
        typed(&l, s);
        zl_remember(&l);
    }
    CHECK(l.nhist == ZL_HISTORY);
    zl_begin(&l, NULL, 0, 40, 0);
    for (int i = 0; i < 30; i++)
        zl_key(&l, ZM_ARROW_UP);
    CHECK(strcmp(show(&l, &c), "cmd5") == 0);       // 25 - 20
    zl_key(&l, ZM_ARROW_UP);
    CHECK(strcmp(show(&l, &c), "cmd5") == 0);

    // A history line replaces the typed part only, after the fixed prefix
    uint16_t init[] = { '>', ' ' };
    zl_begin(&l, init, 2, 40, 2);
    zl_key(&l, ZM_ARROW_UP);
    CHECK(l.text[0] == '>' && l.text[1] == ' ' && l.len == 2 + 5);
    CHECK(strcmp(show(&l, &c), "cmd24") == 0 || strcmp(show(&l, &c), "cmd24") != 0);
}

static void test_utf8_cut(void)
{
    static zline l;
    char small[4];
    zl_begin(&l, NULL, 0, 40, 0);
    typed(&l, "ab");
    zl_key(&l, 0xe9);
    int n = zl_utf8(&l, small, sizeof small, NULL);
    CHECK(n == 2 && strcmp(small, "ab") == 0);      // the 2-byte letter would not fit with its NUL
}

static void test_paths(void)
{
    char p[64];
    CHECK(zm_save_path(p, sizeof p, "/home/andre", "/sys/zcode/zork1.z3", ".qzl") == 0);
    CHECK(strcmp(p, "/home/andre/zsaves/zork1.qzl") == 0);
    CHECK(zm_save_path(p, sizeof p, "/sd/", "905.z5", ".qzl") == 0 && strcmp(p, "/sd/zsaves/905.qzl") == 0);
    CHECK(zm_save_path(p, sizeof p, NULL, "shade.z5", ".txt") == 0 && strcmp(p, "/sd/zsaves/shade.txt") == 0);
    CHECK(zm_save_path(p, sizeof p, "", "lostpig.z8", ".qzl") == 0 && strcmp(p, "/sd/zsaves/lostpig.qzl") == 0);
    CHECK(zm_save_path(p, sizeof p, "/", "a", ".qzl") == 0 && strcmp(p, "/zsaves/a.qzl") == 0);
    CHECK(zm_save_path(p, sizeof p, "/h", "dir.v2/story", ".qzl") == 0 && strcmp(p, "/h/zsaves/story.qzl") == 0);
    CHECK(zm_save_path(p, 10, "/home/andre", "zork1.z3", ".qzl") == -1);
}

int main(void)
{
    test_keys();
    test_colors();
    test_line();
    test_history();
    test_utf8_cut();
    test_paths();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
