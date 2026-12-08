// Host tests for libvterm as the SDK vendors it (task 15.2): the screen model
// the GUI terminal (9.3) and the SSH client (8.12) will rely on.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vterm.h>

#define ROWS 5
#define COLS 20

typedef struct {
    VTerm *vt;
    VTermScreen *screen;
} term;

static term term_new(int rows, int cols)
{
    term t;
    t.vt = vterm_new(rows, cols);
    assert(t.vt != NULL);
    vterm_set_utf8(t.vt, 1);
    t.screen = vterm_obtain_screen(t.vt);
    vterm_screen_enable_altscreen(t.screen, 1);
    vterm_screen_reset(t.screen, 1);
    return t;
}

static void feed(term *t, const char *s)
{
    vterm_input_write(t->vt, s, strlen(s));
}

// Row r as UTF-8 with trailing blanks trimmed.
static void row_text(term *t, int r, char *out, size_t size)
{
    int cols;
    vterm_get_size(t->vt, NULL, &cols);
    size_t n = vterm_screen_get_text(t->screen, out, size - 1,
                                     (VTermRect){ .start_row = r, .end_row = r + 1, .start_col = 0, .end_col = cols });
    out[n] = '\0';
    while (n > 0 && out[n - 1] == ' ')
        out[--n] = '\0';
}

static void expect_row(term *t, int r, const char *want)
{
    char got[256];
    row_text(t, r, got, sizeof got);
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "row %d: got \"%s\", want \"%s\"\n", r + 1, got, want);
        abort();
    }
}

// The 5-row screen as rows joined by '|' is easier to read than five calls.
static void expect_rows(term *t, const char *r0, const char *r1, const char *r2,
                        const char *r3, const char *r4)
{
    expect_row(t, 0, r0);
    expect_row(t, 1, r1);
    expect_row(t, 2, r2);
    expect_row(t, 3, r3);
    expect_row(t, 4, r4);
}

static void expect_cursor(term *t, int row, int col)   // 1-based
{
    VTermPos p;
    vterm_state_get_cursorpos(vterm_obtain_state(t->vt), &p);
    if (p.row + 1 != row || p.col + 1 != col) {
        fprintf(stderr, "cursor: got %d,%d, want %d,%d\n", p.row + 1, p.col + 1, row, col);
        abort();
    }
}

static VTermScreenCell cell_at(term *t, int row, int col)
{
    VTermScreenCell c;
    vterm_screen_get_cell(t->screen, (VTermPos){ row - 1, col - 1 }, &c);
    return c;
}

static void test_text(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "hello\r\nworld");
    expect_rows(&t, "hello", "world", "", "", "");
    expect_cursor(&t, 2, 6);
    vterm_free(t.vt);
}

static void test_wrap_and_scroll(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "abcdefghijklmnopqrstu");           // 21 characters
    expect_rows(&t, "abcdefghijklmnopqrst", "u", "", "", "");
    expect_cursor(&t, 2, 2);
    feed(&t, "\r\n2\r\n3\r\n4\r\n5");            // past the bottom row
    expect_rows(&t, "u", "2", "3", "4", "5");
    vterm_free(t.vt);
}

static void test_cursor_moves(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "\033[3;5H");
    expect_cursor(&t, 3, 5);
    feed(&t, "\033[A");
    expect_cursor(&t, 2, 5);
    feed(&t, "\033[2B");
    expect_cursor(&t, 4, 5);
    feed(&t, "\033[3C");
    expect_cursor(&t, 4, 8);
    feed(&t, "\033[2D");
    expect_cursor(&t, 4, 6);
    feed(&t, "\033[99;99H");
    expect_cursor(&t, 5, 20);
    feed(&t, "\033[99A\033[99D");
    expect_cursor(&t, 1, 1);
    feed(&t, "\033[4;4H\033[H");
    expect_cursor(&t, 1, 1);
    vterm_free(t.vt);
}

static void fill(term *t)
{
    feed(t, "\033[H\033[2J");
    feed(t, "aaaaaaaaaa\r\nbbbbbbbbbb\r\ncccccccccc\r\ndddddddddd\r\neeeeeeeeee");
}

static void test_erase(void)
{
    term t = term_new(ROWS, COLS);
    fill(&t);
    feed(&t, "\033[3;4H\033[J");                 // ED 0: cursor to end
    expect_rows(&t, "aaaaaaaaaa", "bbbbbbbbbb", "ccc", "", "");
    fill(&t);
    feed(&t, "\033[3;4H\033[1J");                // ED 1: start to cursor
    expect_rows(&t, "", "", "    cccccc", "dddddddddd", "eeeeeeeeee");
    feed(&t, "\033[2J");                         // ED 2: all
    expect_rows(&t, "", "", "", "", "");
    fill(&t);
    feed(&t, "\033[2;4H\033[K");                 // EL 0
    expect_row(&t, 1, "bbb");
    feed(&t, "\033[3;4H\033[1K");                // EL 1
    expect_row(&t, 2, "    cccccc");
    feed(&t, "\033[4;4H\033[2K");                // EL 2
    expect_row(&t, 3, "");
    expect_row(&t, 4, "eeeeeeeeee");
    vterm_free(t.vt);
}

static void test_scroll_region(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "1\r\n2\r\n3\r\n4\r\n5");
    feed(&t, "\033[2;4r");                       // rows 2-4
    feed(&t, "\033[4;1H\n");                     // line feed at the region's bottom
    expect_rows(&t, "1", "3", "4", "", "5");
    vterm_free(t.vt);
}

static void test_insert_delete(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "abcdef\033[1;3H\033[2@");          // ICH 2 at column 3
    expect_row(&t, 0, "ab  cdef");
    feed(&t, "\033[2P");                         // DCH 2
    expect_row(&t, 0, "abcdef");
    fill(&t);
    feed(&t, "\033[2;1H\033[L");                 // IL
    expect_rows(&t, "aaaaaaaaaa", "", "bbbbbbbbbb", "cccccccccc", "dddddddddd");
    feed(&t, "\033[M");                          // DL
    expect_rows(&t, "aaaaaaaaaa", "bbbbbbbbbb", "cccccccccc", "dddddddddd", "");
    vterm_free(t.vt);
}

static void test_sgr(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "\033[1mB\033[0m\033[7mR\033[0m\033[31;44mC\033[0m");
    feed(&t, "\033[38;5;196mI\033[38;2;1;2;3mT\033[0mN");
    VTermScreenCell c = cell_at(&t, 1, 1);
    assert(c.attrs.bold && !c.attrs.reverse);
    c = cell_at(&t, 1, 2);
    assert(c.attrs.reverse && !c.attrs.bold);
    c = cell_at(&t, 1, 3);
    assert(VTERM_COLOR_IS_INDEXED(&c.fg) && c.fg.indexed.idx == 1);
    assert(VTERM_COLOR_IS_INDEXED(&c.bg) && c.bg.indexed.idx == 4);
    c = cell_at(&t, 1, 4);
    assert(VTERM_COLOR_IS_INDEXED(&c.fg) && c.fg.indexed.idx == 196);
    c = cell_at(&t, 1, 5);
    assert(VTERM_COLOR_IS_RGB(&c.fg));
    assert(c.fg.rgb.red == 1 && c.fg.rgb.green == 2 && c.fg.rgb.blue == 3);
    c = cell_at(&t, 1, 6);                       // after the reset
    assert(!c.attrs.bold && !c.attrs.reverse);
    assert(VTERM_COLOR_IS_DEFAULT_FG(&c.fg) && VTERM_COLOR_IS_DEFAULT_BG(&c.bg));
    vterm_free(t.vt);
}

static void test_utf8(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "\xC3\xA9\xE2\x82\xAC");            // e acute, euro sign
    expect_row(&t, 0, "\xC3\xA9\xE2\x82\xAC");
    expect_cursor(&t, 1, 3);
    feed(&t, "\r\n\xE4\xB8\xAD" "x");            // wide character: 2 cells
    expect_row(&t, 1, "\xE4\xB8\xAD" "x");
    expect_cursor(&t, 2, 4);
    VTermScreenCell c = cell_at(&t, 2, 1);
    assert(c.chars[0] == 0x4E2D && c.width == 2);
    feed(&t, "\r\n\xFF");                        // malformed byte
    c = cell_at(&t, 3, 1);
    assert(c.chars[0] == 0xFFFD);
    feed(&t, "\r\n\xE2");                        // a sequence split across writes
    feed(&t, "\x82\xAC");
    expect_row(&t, 3, "\xE2\x82\xAC");
    vterm_free(t.vt);
}

static void test_split_escape(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "\033[");
    feed(&t, "3;5H");
    expect_cursor(&t, 3, 5);
    vterm_free(t.vt);
}

static void test_altscreen(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "main");
    feed(&t, "\033[?1049h");
    expect_rows(&t, "", "", "", "", "");
    feed(&t, "\033[1;1Halt");
    expect_row(&t, 0, "alt");
    feed(&t, "\033[?1049l");
    expect_row(&t, 0, "main");
    expect_cursor(&t, 1, 5);
    vterm_free(t.vt);
}

static void test_replies(void)
{
    term t = term_new(ROWS, COLS);
    char buf[64];
    feed(&t, "\033[3;5H\033[6n");
    size_t n = vterm_output_read(t.vt, buf, sizeof buf - 1);
    buf[n] = '\0';
    assert(strcmp(buf, "\033[3;5R") == 0);
    feed(&t, "\033[c");
    n = vterm_output_read(t.vt, buf, sizeof buf - 1);
    buf[n] = '\0';
    assert(n > 3 && strncmp(buf, "\033[?", 3) == 0);
    vterm_free(t.vt);
}

static void test_resize(void)
{
    term t = term_new(ROWS, COLS);
    feed(&t, "top left");
    vterm_set_size(t.vt, 3, 10);
    expect_row(&t, 0, "top left");
    vterm_set_size(t.vt, ROWS, COLS);
    expect_row(&t, 0, "top left");
    vterm_free(t.vt);
}

static VTermRect damaged;
static int damage_calls;

static int on_damage(VTermRect rect, void *user)
{
    (void)user;
    if (damage_calls++ == 0)
        damaged = rect;
    return 1;
}

static void test_damage(void)
{
    term t = term_new(ROWS, COLS);
    static const VTermScreenCallbacks cb = { .damage = on_damage };
    vterm_screen_set_callbacks(t.screen, &cb, NULL);
    feed(&t, "\033[2;3H");
    damage_calls = 0;
    feed(&t, "x");
    vterm_screen_flush_damage(t.screen);
    assert(damage_calls > 0);
    assert(damaged.start_row <= 1 && damaged.end_row >= 2);
    assert(damaged.start_col <= 2 && damaged.end_col >= 3);
    vterm_free(t.vt);
}

static void test_alloc_free(void)
{
    for (int i = 0; i < 100; i++) {
        term t = term_new(50, 160);
        feed(&t, "x\033[?1049hy");
        vterm_free(t.vt);
    }
}

int main(void)
{
    test_text();
    test_wrap_and_scroll();
    test_cursor_moves();
    test_erase();
    test_scroll_region();
    test_insert_delete();
    test_sgr();
    test_utf8();
    test_split_escape();
    test_altscreen();
    test_replies();
    test_resize();
    test_damage();
    test_alloc_free();
    puts("test_vterm: all passed");
    return 0;
}
