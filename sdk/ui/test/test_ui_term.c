// Host tests for the terminal widget (sdk/ui/term/, task 9.3a) against the
// fake window manager and the real libvterm. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_term.h"
#include "ui_term_internal.h"

#define HID_A 0x04
#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_F1 0x3A
#define HID_UP 0x52
#define HID_DOWN 0x51
#define HID_C 0x06
#define HID_V 0x19
#define HID_PAGEUP 0x4B
#define HID_PAGEDOWN 0x4E

static ui_window *win;
static ui_widget *term;
static char input[256];
static size_t input_len;
static char title[128];
static int resized, bells;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    switch (event) {
    case UI_TERM_INPUT: {
        const ui_term_data *d = arg;
        assert(input_len + d->len < sizeof input);
        memcpy(input + input_len, d->bytes, d->len);
        input_len += d->len;
        input[input_len] = '\0';
        break;
    }
    case UI_TERM_TITLE:
        snprintf(title, sizeof title, "%s", (const char *)arg);
        break;
    case UI_TERM_RESIZED:
        resized++;
        break;
    case UI_TERM_BELL:
        bells++;
        break;
    }
}

static void flush(void)
{
    assert(ui_dispatch() == 0);
}

static void setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("T", 600, 400, UI_RESIZABLE);
    assert(win != NULL);
    term = ui_term_new(win, 0, 0, 10, 40);
    assert(term != NULL);
    ui_on(term, UI_TERM_INPUT, on_event, NULL);
    ui_on(term, UI_TERM_TITLE, on_event, NULL);
    ui_on(term, UI_TERM_RESIZED, on_event, NULL);
    ui_on(term, UI_TERM_BELL, on_event, NULL);
    input_len = 0;
    input[0] = '\0';
    title[0] = '\0';
    resized = bells = 0;
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });   // the keyboard
    flush();
    assert(ui_widget_has_focus(term));
    fake_clear();
}

static void put(const char *s)
{
    assert(ui_term_write(term, s, strlen(s)) == 0);
    flush();
}

static void repaint(void)
{
    fake_clear();
    ui_widget_invalidate(term);
    flush();
}

static void key(int hid, uint32_t ch, unsigned mods)
{
    fake_key(1, hid, ch, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, ch, mods, false);
    assert(ui_dispatch() == 0);
}

static void input_is(const char *want)
{
    if (strcmp(input, want) != 0) {
        fprintf(stderr, "input \"%s\" (%zu bytes), want \"%s\"\n", input, input_len, want);
        assert(false);
    }
    input_len = 0;
    input[0] = '\0';
}

static void log_has(const char *line)
{
    if (fake_count(line) < 1) {
        fprintf(stderr, "no \"%s\" in:\n%s\n", line, fake_log());
        assert(false);
    }
}

static void teardown(void)
{
    ui_exit();
}

// ---- Size ----------------------------------------------------------------------

static void test_size(void)
{
    setup();
    int rows, cols;
    ui_term_size(term, &rows, &cols);
    assert(rows == 10 && cols == 40);
    ui_size px = ui_term_pixels(term, 25, 80);
    assert(px.w == 560 + UI_SCROLL_SIZE && px.h == 350);   // the 7x14 font
    // The widget is the size of its cells.
    int x, y, w, h;
    ui_widget_rect(term, &x, &y, &w, &h);
    assert(w == 280 + UI_SCROLL_SIZE && h == 140);
    // A resize to 10x40 cells' worth of pixels: whole cells, plus a strip.
    ui_widget_move(term, 0, 0, 7 * 20 + 3 + UI_SCROLL_SIZE, 14 * 5 + 5);
    ui_term_size(term, &rows, &cols);
    assert(rows == 5 && cols == 20 && resized == 1);
    ui_widget_move(term, 0, 0, 7 * 20 + 6 + UI_SCROLL_SIZE, 14 * 5);   // the same cells: nothing to report
    assert(resized == 1);
    // Text at the top left survives; the cell grid is the new one.
    put("hello");
    ui_widget_move(term, 0, 0, 7 * 10 + UI_SCROLL_SIZE, 14 * 3);
    ui_term_size(term, &rows, &cols);
    assert(rows == 3 && cols == 10 && resized == 2);
    repaint();
    log_has("text 0,0 f0 c15 bg0 \"hello\"");
    // Errors.
    assert(ui_term_new(win, 0, 0, 0, 80) == NULL);
    teardown();
}

// ---- Colors and painting ---------------------------------------------------------

static void test_paint(void)
{
    setup();
    put("hi");
    repaint();
    // Default colors: white on black; the cursor's block (lime) after the text.
    log_has("text 0,0 f0 c15 bg0 \"hi\"");
    log_has("text 14,0 f0 c0 bg6 \" \"");
    // Red, bright blue (ANSI 12: the card's sky blue), 256-color and true-color reds.
    put("\r\n\033[31mR\033[0m \033[1;34mB\033[0m \033[38;5;196mX\033[0m \033[38;2;255;0;0mT");
    repaint();
    log_has("text 0,14 f0 c8 bg0 \"R\"");
    log_has("text 14,14 f0 c5 bg0 \"B\"");
    log_has("text 28,14 f0 c8 bg0 \"X\"");
    log_has("text 42,14 f0 c8 bg0 \"T\"");
    teardown();
}

static void test_bright(void)
{
    setup();
    put("\033[1;31mR\033[0m \033[91mS");
    repaint();
    // Bold red is bright red: the card's table has the dark orange there.
    log_has("text 0,0 f0 c10 bg0 \"R\"");
    log_has("text 14,0 f0 c10 bg0 \"S\"");
    teardown();
}

static void test_colors_table(void)
{
    // ANSI 0-15 on the card's palette, the grays by the gray chosen.
    static const uint8_t want[16] = { 0, 8, 4, 12, 3, 9, 5, 15, 5, 10, 6, 14, 5, 11, 7, 15 };
    // The mapping itself, one by one: put each color alone on a fresh screen.
    for (int i = 0; i < 16; i++) {
        setup();
        char s[32];
        snprintf(s, sizeof s, "\033[%dmz", i < 8 ? 30 + i : 82 + i);
        put(s);
        repaint();
        char line[64];
        snprintf(line, sizeof line, "text 0,0 f0 c%d bg0 \"z", want[i]);
        log_has(line);
        teardown();
    }
}

static void test_default_colors(void)
{
    setup();
    assert(ui_term_set_colors(term, 2, 7) == 0);
    put("x\033[7my");
    repaint();
    log_has("text 0,0 f0 c2 bg7 \"x\"");
    log_has("text 7,0 f0 c7 bg2 \"y\"");   // reverse video swaps them
    assert(ui_term_set_colors(term, 16, 0) == -1);
    teardown();
}

static void test_cursor_config(void)
{
    setup();
    assert(ui_term_set_cursor(term, 16, 0, true) == -1);
    assert(ui_term_set_cursor(term, 1, 3, true) == -1);
    assert(ui_term_set_cursor(term, -1, 0, true) == -1);
    // Block in color 3: the cell inverted in it.
    assert(ui_term_set_cursor(term, 3, UI_TERM_CURSOR_BLOCK, false) == 0);
    put("ab");
    repaint();
    log_has("text 14,0 f0 c0 bg3 \" \"");
    // Steady: still on after a blink period.
    fake_advance(500);
    flush();
    repaint();
    assert(fake_count("bg3") == 1);
    // Underline and bar draw a rectangle in the color.
    assert(ui_term_set_cursor(term, 5, UI_TERM_CURSOR_UNDERLINE, true) == 0);
    key(HID_A, 'a', 0);   // a key starts the blink phase with the cursor shown
    repaint();
    log_has("rect 14,12 7x2 c5 fill");
    // A program's DECSCUSR (steady bar) still overrides.
    put("\033[6 q");
    key(HID_A, 'a', 0);
    repaint();
    log_has("rect 14,0 2x14 c5 fill");
    teardown();
}

static void test_damage_only(void)
{
    setup();
    put("hello");
    // A write of one character repaints that cell, and the cursor's cells.
    fake_clear();
    put("!");
    log_has("text 35,0 f0 c15 bg0 \"!");
    assert(fake_count("\"hello\"") == 0 && fake_count("text 0,14") == 0);
    // Nothing else in the batch is wider than a few cells.
    assert(fake_count("text 0,0") == 0);
    teardown();
}

static void test_strips(void)
{
    setup();
    ui_widget_move(term, 0, 0, 7 * 10 + 4 + UI_SCROLL_SIZE, 14 * 3 + 5);
    repaint();
    log_has("rect 70,0 4x47 c0 fill");   // right of the cells
    log_has("rect 0,42 70x5 c0 fill");   // below them
    teardown();
}

static void test_attrs(void)
{
    setup();
    put("\033[4mu\033[0m\033[9ms\033[0m");
    repaint();
    log_has("rect 0,12 7x1 c15 fill");   // underline: the row before the last
    log_has("rect 7,7 7x1 c15 fill");    // strike through the middle
    teardown();
}

static void test_scroll(void)
{
    setup();
    for (int i = 0; i < 10; i++)
        put("line\r\n");   // the 10th scrolls the screen by one
    fake_clear();
    put("x\r\n");
    // A scroll damages (at least) the rows that moved: row 0 is repainted.
    log_has("text 0,0 f0 c15 bg0 \"line");
    teardown();
}

// ---- The cursor ------------------------------------------------------------------

static void phase(bool shows)
{
    repaint();
    assert(fake_count("bg6") == (shows ? 1 : 0));
}

static void test_cursor(void)
{
    setup();
    put("ab");
    repaint();
    log_has("text 14,0 f0 c0 bg6 \" \"");   // the focused block: the cell inverted in lime
    // It blinks: 500 ms later it is off, then on.
    fake_advance(500);
    flush();
    phase(false);
    fake_advance(500);
    flush();
    phase(true);
    // A key restarts the phase and shows the cursor again.
    fake_advance(500);
    flush();
    phase(false);
    key(HID_A, 'a', 0);
    phase(true);
    fake_advance(499);
    flush();
    phase(true);
    // Steady while the program asks (DECSCUSR 2: steady block).
    put("\033[2 q");
    fake_advance(500);
    flush();
    phase(true);
    // Underline and bar shapes.
    put("\033[4 q");
    repaint();
    log_has("rect 14,12 7x2 c6 fill");
    put("\033[6 q");
    repaint();
    log_has("rect 14,0 2x14 c6 fill");
    // Hidden by the program.
    put("\033[?25l");
    repaint();
    assert(fake_count("c6") == 0);
    teardown();
}

static void test_unfocused(void)
{
    setup();
    put("ab");
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = false });
    flush();
    assert(!ui_widget_has_focus(term));
    // A hollow block, steady: no timer.
    repaint();
    log_has("rect 14,0 7x14 c6");
    assert(fake_count("bg6") == 0);
    assert(ui_next_timeout() == -1);
    fake_advance(500);
    flush();
    repaint();
    log_has("rect 14,0 7x14 c6");
    teardown();
}

static void test_blink_text(void)
{
    setup();
    put("\033[5mb\033[0m");
    repaint();
    log_has("\"b\"");
    fake_advance(500);
    flush();
    fake_clear();
    assert(fake_count("c0 bg0 \"b\"") == 0);
    ui_widget_invalidate(term);
    flush();
    log_has("c0 bg0 \"b\"");   // off phase: drawn in the background color
    teardown();
}

// ---- Keys -------------------------------------------------------------------------

static void test_keys(void)
{
    setup();
    key(HID_A, 'a', 0);
    input_is("a");
    key(HID_A, 'c', UI_MOD_CTRL);
    input_is("\x03");
    key(HID_UP, 0, 0);
    input_is("\033[A");
    key(HID_PAGEUP, 0, 0);
    input_is("\033[5~");
    key(0x4E, 0, 0);
    input_is("\033[6~");
    put("\033[?1h");
    key(HID_UP, 0, 0);
    input_is("\033OA");
    key(HID_F1, 0, 0);
    input_is("\033OP");
    key(HID_A, 'x', UI_MOD_ALT);
    input_is("\033x");
    key(HID_ENTER, '\r', 0);
    input_is("\r");
    key(HID_BACKSPACE, 0, 0);
    input_is("\x7f");
    // Tab and Esc go to the program, not to the window.
    key(HID_TAB, '\t', 0);
    input_is("\t");
    key(HID_ESC, 0, 0);
    input_is("\033");
    // Non-ASCII: UTF-8.
    key(HID_A, 0xE9, 0);
    input_is("\xC3\xA9");
    // Shift+F10 is F10 for the program (not the widget's context menu).
    key(0x43, 0, UI_MOD_SHIFT);
    input_is("\033[21;2~");
    teardown();
}

static void test_replies(void)
{
    setup();
    put("\033[3;5H\033[6n");
    input_is("\033[3;5R");
    teardown();
}


// ---- Scrollback ring ------------------------------------------------------------

static void fill_row(VTermScreenCell *cells, int cols, const char *text)
{
    size_t n = strlen(text);
    for (int i = 0; i < cols; i++) {
        ui_term__blank_cell(&cells[i]);
        if ((size_t)i < n)
            cells[i].chars[0] = (unsigned char)text[i];
    }
}

static char first_char(const ui_term_sb *sb, int n, int cols)
{
    VTermScreenCell cells[40];
    assert(ui_term__sb_get(sb, n, cols, cells));
    return (char)cells[0].chars[0];
}

static void test_ring(void)
{
    VTermScreenCell cells[40];
    ui_term_sb *sb = ui_term__sb_new(3);
    assert(sb != NULL && ui_term__sb_count(sb) == 0);
    assert(!ui_term__sb_pop(sb, 10, cells));
    for (char c = 'a'; c <= 'e'; c++) {
        char text[2] = { c, '\0' };
        fill_row(cells, 10, text);
        assert(ui_term__sb_push(sb, 10, cells) == 0);
    }
    // Past capacity the oldest go: c, d, e stay.
    assert(ui_term__sb_count(sb) == 3 && ui_term__sb_dropped(sb) == 2);
    assert(first_char(sb, 0, 10) == 'c' && first_char(sb, 2, 10) == 'e');
    assert(!ui_term__sb_get(sb, 3, 10, cells));
    // Another width: cut, or padded with blanks; styles and wide characters survive.
    fill_row(cells, 10, "xy");
    cells[1].attrs.bold = 1;
    vterm_color_indexed(&cells[1].fg, 4);
    cells[2].chars[0] = 0x4E2D;
    cells[2].width = 2;
    cells[3].chars[0] = (uint32_t)-1;
    assert(ui_term__sb_push(sb, 10, cells) == 0);
    VTermScreenCell got[40];
    assert(ui_term__sb_pop(sb, 20, got));
    assert(got[0].chars[0] == 'x' && got[1].chars[0] == 'y' && got[1].attrs.bold);
    assert(VTERM_COLOR_IS_INDEXED(&got[1].fg) && got[1].fg.indexed.idx == 4);
    assert(!got[0].attrs.bold && VTERM_COLOR_IS_DEFAULT_FG(&got[0].fg));
    assert(got[2].chars[0] == 0x4E2D && got[2].width == 2 && got[3].chars[0] == (uint32_t)-1);
    assert(got[15].chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&got[15].bg));
    // The newest comes back first.
    assert(ui_term__sb_pop(sb, 10, got) && got[0].chars[0] == 'e');
    assert(ui_term__sb_count(sb) == 1);   // d
    fill_row(cells, 10, "abcdefghij");
    ui_term__sb_push(sb, 10, cells);
    assert(ui_term__sb_full(sb, 1) && !ui_term__sb_full(sb, 0));
    assert(ui_term__sb_pop(sb, 4, got) && got[3].chars[0] == 'd');   // cut to 4 columns
    // Capacity changes keep the newest.
    ui_term__sb_push(sb, 10, cells);
    assert(ui_term__sb_count(sb) == 2);
    assert(ui_term__sb_set_capacity(sb, 1) == 0);
    assert(ui_term__sb_count(sb) == 1 && first_char(sb, 0, 10) == 'a');
    ui_term__sb_clear(sb);
    assert(ui_term__sb_count(sb) == 0);
    ui_term__sb_free(sb);
    // Capacity 0 keeps nothing, but counts the rows.
    sb = ui_term__sb_new(0);
    assert(ui_term__sb_push(sb, 10, cells) == 0);
    assert(ui_term__sb_count(sb) == 0 && ui_term__sb_dropped(sb) == 1);
    assert(!ui_term__sb_pop(sb, 10, got));
    ui_term__sb_clear(sb);
    ui_term__sb_free(sb);
}

// ---- Scrollback in the widget -----------------------------------------------------

#define PX(col) ((col) * 7 + 3)   // a point inside the cell (7x14 font)
#define PY(row) ((row) * 14 + 5)

// Lines "L01".."L<n>", the last without a line break: 10 rows show the last 10.
static void lines(int n)
{
    for (int i = 1; i <= n; i++) {
        char text[16];
        snprintf(text, sizeof text, i < n ? "L%02d\r\n" : "L%02d", i);
        put(text);
    }
}

static void top_is(const char *line)
{
    repaint();
    char want[64];
    snprintf(want, sizeof want, "text 0,0 f0 c15 bg0 \"%s", line);
    log_has(want);
}

static void test_scrollback(void)
{
    setup();
    lines(30);   // 20 rows scrolled off
    top_is("L21");
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);   // a page: 10 rows
    assert(input_len == 0);             // not for the program
    top_is("L11");
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    top_is("L01");
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);   // the oldest is the limit
    top_is("L01");
    key(HID_DOWN, 0, UI_MOD_SHIFT);     // a line
    top_is("L02");
    key(HID_PAGEDOWN, 0, UI_MOD_SHIFT);
    top_is("L12");
    // The cursor is out of the view.
    assert(fake_count("bg6") == 0);
    // A key for the program snaps back to the bottom.
    key(0x04, 'a', 0);
    input_is("a");
    top_is("L21");
    // Output does too.
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    top_is("L11");
    put("z");
    top_is("L21");
    // A bare Shift is no key for the program.
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    fake_key(1, 0xE1, 0, UI_MOD_SHIFT, true);
    flush();
    top_is("L11");
    teardown();
}

static void test_wheel(void)
{
    setup();
    lines(30);
    fake_press(1, 3, PX(5), PY(5), true);   // wheel up: 3 rows
    flush();
    top_is("L18");
    fake_press(1, 4, PX(5), PY(5), true);   // down
    flush();
    top_is("L21");
    fake_press(1, 4, PX(5), PY(5), true);   // already at the bottom
    flush();
    top_is("L21");
    teardown();
}

static void test_alt_screen(void)
{
    setup();
    lines(30);
    put("\033[?1049h");
    lines(30);   // no scrollback on the alternate screen
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    input_is("\033[5;2~");   // the program's
    fake_press(1, 3, PX(5), PY(5), true);
    flush();
    top_is("L21");
    put("\033[?1049l");
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);   // the main screen's scrollback is back
    top_is("L11");
    teardown();
}

static void test_clear_scrollback(void)
{
    setup();
    lines(30);
    ui_term_clear_scrollback(term);
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    top_is("L21");
    lines(30);
    put("\033[3J");   // the program asks for it too
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    top_is("L21");
    assert(ui_term_set_scrollback(term, 5) == 0);
    lines(30);
    key(HID_PAGEUP, 0, UI_MOD_SHIFT);
    top_is("L16");   // 5 rows kept
    assert(ui_term_set_scrollback(term, -1) == -1);
    teardown();
}

// ---- Selection ----------------------------------------------------------------------

static void drag(int c0, int r0, int c1, int r1)
{
    fake_press(1, 0, PX(c0), PY(r0), true);
    flush();
    fake_move(1, PX(c1), PY(r1), 1);
    flush();
    fake_press(1, 0, PX(c1), PY(r1), false);
    flush();
}

static void clip_is(const char *want)
{
    if (strcmp(fake_clip(), want) != 0) {
        fprintf(stderr, "clipboard \"%s\", want \"%s\"\n", fake_clip(), want);
        assert(false);
    }
}

static void test_selection(void)
{
    setup();
    put("\r\nXXabcd  \r\nEFGHIJ");
    drag(2, 1, 3, 2);
    clip_is("abcd\nEFGH");   // copied on release
    repaint();
    log_has("c0 bg15");      // drawn inverted
    // The other way round gives the same text; trailing blanks go.
    fake_clip_put(WM_CLIP_TEXT, "");
    drag(3, 2, 2, 1);
    clip_is("abcd\nEFGH");
    drag(4, 1, 20, 1);
    clip_is("cd");
    // A click selects nothing and takes the old selection away.
    fake_clip_put(WM_CLIP_TEXT, "kept");
    fake_press(1, 0, PX(1), PY(1), true);
    flush();
    fake_press(1, 0, PX(1), PY(1), false);
    flush();
    clip_is("kept");
    repaint();
    assert(fake_count("bg15") == 0);
    teardown();
}

static void test_selection_wrap_wide(void)
{
    setup();
    char text[64];
    memset(text, 'a', 40);
    memcpy(text + 40, "bcd", 4);
    put(text);   // one row full, wrapped onto the next
    drag(0, 0, 10, 1);
    char want[64];
    memset(want, 'a', 40);
    memcpy(want + 40, "bcd", 4);
    clip_is(want);   // no line break at the wrap
    put("\r\n\r\na\xE4\xB8\xAD" "b");   // a, a wide character in columns 1-2, b
    drag(2, 3, 3, 3);   // from the right half
    clip_is("\xE4\xB8\xAD" "b");
    teardown();
}

static void test_double_click(void)
{
    setup();
    put("ls /sys/tests/hello now\r\na    b");
    fake_press(1, 0, PX(8), PY(0), true);
    flush();
    fake_press(1, 0, PX(8), PY(0), false);
    flush();
    fake_press_double(1, 0, PX(8), PY(0));
    flush();
    fake_press(1, 0, PX(8), PY(0), false);
    flush();
    clip_is("/sys/tests/hello");
    // Dragging after it grows by words.
    fake_press_double(1, 0, PX(8), PY(0));
    flush();
    fake_move(1, PX(21), PY(0), 1);
    flush();
    fake_press(1, 0, PX(21), PY(0), false);
    flush();
    clip_is("/sys/tests/hello now");
    // A run of blanks is selected as a run.
    fake_press_double(1, 0, PX(3), PY(1));
    flush();
    repaint();
    log_has("text 7,14 f0 c0 bg15 \"    \"");
    teardown();
}

static void test_selection_cleared(void)
{
    setup();
    put("one\r\ntwo\r\nthree");
    drag(0, 1, 2, 1);
    repaint();
    assert(fake_count("bg15") >= 1);
    put("\r\nfour");   // elsewhere: the selection stays
    repaint();
    assert(fake_count("bg15") >= 1);
    put("\033[2;1HXYZ");   // over it: gone
    repaint();
    assert(fake_count("bg15") == 0);
    teardown();
    // Scrolling moves the text but keeps the selection on it.
    setup();
    put("\r\nsel\r\n");
    drag(0, 1, 2, 1);
    lines(30);   // "sel" is in the scrollback now
    for (int i = 0; i < 3; i++)
        key(HID_PAGEUP, 0, UI_MOD_SHIFT);   // to the top
    repaint();
    assert(fake_count("bg15") >= 1);
    teardown();
}

static void test_select_all(void)
{
    setup();
    lines(15);   // 5 rows in the scrollback
    assert(ui_widget_edit(term, UI_EDIT_COPY) == 0);   // nothing selected
    assert(ui_widget_edit(term, UI_EDIT_SELECT_ALL) == 1);
    assert(ui_widget_edit(term, UI_EDIT_COPY) == 1);
    clip_is("L01\nL02\nL03\nL04\nL05\nL06\nL07\nL08\nL09\nL10\nL11\nL12\nL13\nL14\nL15");
    assert(ui_widget_edit(term, UI_EDIT_CUT) == 0);
    teardown();
}

static void test_select_scrolled(void)
{
    setup();
    lines(30);
    // Dragged past the top edge: the view scrolls and the selection follows.
    fake_press(1, 0, PX(0), PY(0), true);
    flush();
    fake_move(1, PX(2), -5, 1);
    flush();
    fake_advance(50);
    flush();
    fake_advance(50);
    flush();
    top_is("L1");   // L19, from its third character inverted
    log_has("text 14,0 f0 c0 bg15 \"9");
    fake_press(1, 0, PX(2), -5, false);
    flush();
    clip_is("9\nL20\nL");   // L19 from column 2, L20, L21 up to column 0
    teardown();
}

// ---- Clipboard and paste ----------------------------------------------------------

static void test_paste(void)
{
    setup();
    fake_clip_put(WM_CLIP_TEXT, "a\nb\x01\x1b" "c\tz");
    fake_press(1, 2, PX(5), PY(5), true);   // middle click
    flush();
    fake_press(1, 2, PX(5), PY(5), false);
    flush();
    input_is("a\rbc\tz");   // line breaks as Enter, controls dropped
    put("\033[?2004h");
    fake_press(1, 2, PX(5), PY(5), true);
    flush();
    input_is("\033[200~a\nbc\tz\033[201~");
    key(HID_V, 0, UI_MOD_CTRL | UI_MOD_SHIFT);
    input_is("\033[200~a\nbc\tz\033[201~");
    assert(ui_widget_edit(term, UI_EDIT_PASTE) == 1);
    input_is("\033[200~a\nbc\tz\033[201~");
    put("\033[?2004l");
    // An empty clipboard pastes nothing.
    fake_clip_put(WM_CLIP_TEXT, "");
    key(HID_V, 0, UI_MOD_CTRL | UI_MOD_SHIFT);
    assert(input_len == 0);
    // Ctrl+Shift+C copies the selection again; plain Ctrl+C is the interrupt.
    put("hello");
    drag(0, 0, 4, 0);
    fake_clip_put(WM_CLIP_TEXT, "other");
    key(HID_C, 0, UI_MOD_CTRL | UI_MOD_SHIFT);
    clip_is("hello");
    assert(input_len == 0);
    key(HID_C, 'c', UI_MOD_CTRL);
    input_is("\003");
    teardown();
}

// ---- Inset ---------------------------------------------------------------------------

static void test_inset(void)
{
    setup();   // 7x14 font; the widget is 40x10 cells and the bar
    ui_size px = ui_term_pixels(term, 25, 80);
    assert(px.w == 560 + UI_SCROLL_SIZE && px.h == 350);   // no inset yet
    assert(ui_term_set_inset(term, 5, 3) == 0);
    px = ui_term_pixels(term, 25, 80);
    assert(px.w == 80 * 7 + 10 + UI_SCROLL_SIZE && px.h == 25 * 14 + 6);
    // The widget keeps its size: fewer cells (280 + bar - 10 - bar = 270 -> 38; 140 - 6 -> 9).
    int rows, cols;
    ui_term_size(term, &rows, &cols);
    assert(rows == 9 && cols == 38 && resized == 1);
    assert(ui_term_set_inset(term, 5, 3) == 0 && resized == 1);   // same inset: nothing
    // The text starts inside the inset; the strips are painted around it.
    put("hello");
    repaint();
    log_has("text 5,3 f0 c15 bg0 \"hello\"");
    log_has("rect 0,0 5x140 c0 fill");                       // left
    log_has("rect 5,0 266x3 c0 fill");                       // top
    log_has("rect 271,0 9x140 c0 fill");                     // right of the cells, up to the bar
    log_has("rect 5,129 266x11 c0 fill");                    // below them
    // A press in the left inset is the nearest cell: it selects from cell 0,0.
    fake_press(1, 0, 1, 1, true);
    flush();
    fake_move(1, 5 + 5 * 7 + 1, 3 + 1, 1);
    flush();
    fake_press(1, 0, 5 + 5 * 7 + 1, 3 + 1, false);
    flush();
    clip_is("hello");
    // Presses in the right inset count as the last column.
    put("\033[?1000h");
    fake_press(1, 0, 5 + 38 * 7 + 3, 3 + 14 + 1, true);   // in the right inset
    flush();
    fake_press(1, 0, 5 + 38 * 7 + 3, 3 + 14 + 1, false);
    flush();
    input_is("\033[M F\"\033[M#F\"");   // last column 37 -> 33 + 37, row 1 -> 34
    // In the left inset: column 1 (the nearest cell).
    fake_press(1, 0, 1, 1, true);
    flush();
    fake_press(1, 0, 1, 1, false);
    flush();
    input_is("\033[M !!\033[M#!!");
    // The bar stays at the widget's right edge: a press there is not the program's.
    int x, y, w, h;
    ui_widget_rect(term, &x, &y, &w, &h);
    fake_press(1, 0, w - UI_SCROLL_SIZE / 2, h / 2, true);
    flush();
    fake_press(1, 0, w - UI_SCROLL_SIZE / 2, h / 2, false);
    flush();
    input_is("");
    // Errors keep the old inset.
    assert(ui_term_set_inset(term, -1, 0) == -1 && errno == EINVAL);
    assert(ui_term_set_inset(term, 0, 256) == -1 && errno == EINVAL);
    assert(ui_term_set_inset(win, 1, 1) == -1 && errno == EINVAL);
    ui_term_size(term, &rows, &cols);
    assert(rows == 9 && cols == 38);
    assert(ui_term_set_inset(term, 0, 0) == 0);
    ui_term_size(term, &rows, &cols);
    assert(rows == 10 && cols == 40);
    teardown();
}

// ---- Mouse reports --------------------------------------------------------------------

static void test_mouse_reports(void)
{
    setup();
    put("\033[?1000h");
    fake_press(1, 0, PX(5), PY(3), true);
    flush();
    fake_press(1, 0, PX(5), PY(3), false);
    flush();
    input_is("\033[M &$\033[M#&$");   // X10: button 0, column 5, row 3 (+ 33)
    // Shift: the mouse selects, the program gets nothing.
    put("hello");
    fake_press_mods(1, 0, PX(0), PY(0), true, UI_MOD_SHIFT);
    flush();
    fake_move(1, PX(4), PY(0), 1);
    flush();
    fake_press_mods(1, 0, PX(4), PY(0), false, UI_MOD_SHIFT);
    flush();
    assert(input_len == 0);
    clip_is("hello");
    // SGR form, the wheel and the right button.
    put("\033[?1006h");
    fake_press(1, 0, PX(5), PY(3), true);
    flush();
    fake_press(1, 0, PX(5), PY(3), false);
    flush();
    input_is("\033[<0;6;4M\033[<0;6;4m");
    fake_press(1, 3, PX(5), PY(3), true);
    flush();
    input_is("\033[<64;6;4M");   // wheel up
    fake_clear();
    fake_press(1, 1, PX(5), PY(3), true);
    flush();
    input_is("\033[<2;6;4M");
    assert(fake_count("menu popup") == 0);   // the program has the right button
    fake_press(1, 1, PX(5), PY(3), false);
    flush();
    input_is("\033[<2;6;4m");
    // Drags are reported with ?1002.
    put("\033[?1002h");
    fake_press(1, 0, PX(1), PY(1), true);
    flush();
    fake_move(1, PX(2), PY(1), 1);
    flush();
    fake_press(1, 0, PX(2), PY(1), false);
    flush();
    input_is("\033[<0;2;2M\033[<32;3;2M\033[<0;3;2m");
    // Off again: the mouse selects.
    put("\033[?1002l\033[?1000l");
    drag(0, 0, 4, 0);
    assert(input_len == 0);
    teardown();
}

static char click_line[128];
static int click_col, clicks;

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)user;
    assert(event == UI_TERM_CLICK);
    const ui_term_click *c = arg;
    assert(c->len == strlen(c->line));
    snprintf(click_line, sizeof click_line, "%s", c->line);
    click_col = c->col;
    clicks++;
}

static void ctrl_click(int col, int row, unsigned mods)
{
    fake_press_mods(1, 0, PX(col), PY(row), true, mods);
    flush();
    fake_press_mods(1, 0, PX(col), PY(row), false, mods);
    flush();
}

static void test_click(void)
{
    setup();
    ui_on(term, UI_TERM_CLICK, on_click, NULL);
    put("a.tl:3:5: bad  \r\nna\xC3\xAFve x.lua:2:");
    fake_clip_put(WM_CLIP_TEXT, "kept");
    ctrl_click(9, 0, UI_MOD_CTRL);
    assert(clicks == 1 && strcmp(click_line, "a.tl:3:5: bad") == 0 && click_col == 9);
    ctrl_click(30, 0, UI_MOD_CTRL);   // past the text
    assert(clicks == 2 && click_col == 13);
    ctrl_click(8, 1, UI_MOD_CTRL);    // after a 2-byte character: byte offset
    assert(clicks == 3 && strcmp(click_line, "na\xC3\xAFve x.lua:2:") == 0 && click_col == 9);
    clip_is("kept");   // no selection, nothing copied
    repaint();
    assert(fake_count("bg15") == 0);
    // Plain click and drag: no event.
    ctrl_click(1, 0, 0);
    drag(0, 0, 3, 0);
    assert(clicks == 3);
    // In the scrollback.
    lines(30);
    fake_press(1, 3, PX(0), PY(0), true);   // wheel up
    flush();
    ctrl_click(1, 0, UI_MOD_CTRL);
    assert(clicks == 4 && click_line[0] != '\0');
    // The program has the mouse: Ctrl alone goes to it, Ctrl+Shift is the link click.
    put("\033[?1000h");
    input_len = 0;
    ctrl_click(1, 1, UI_MOD_CTRL);
    assert(clicks == 4 && input_len > 0);
    ctrl_click(1, 1, UI_MOD_CTRL | UI_MOD_SHIFT);
    assert(clicks == 5);
    teardown();
}

static void test_menu(void)
{
    setup();
    fake_press(1, 1, PX(5), PY(3), true);
    flush();
    assert(fake_count("menu popup 1 38,47 5") == 1);   // Copy, Paste, Select All, -, Clear
    fake_press(1, 1, PX(5), PY(3), false);
    flush();
    put("\033[?1000h");
    fake_clear();
    fake_press(1, 1, PX(5), PY(3), true);
    flush();
    input_is("\033[M\"&$");
    assert(fake_count("menu popup") == 0);
    fake_press(1, 1, PX(5), PY(3), false);
    flush();
    input_len = 0;
    input[0] = '\0';
    fake_press_mods(1, 1, PX(5), PY(3), true, UI_MOD_SHIFT);   // Shift: the menu
    flush();
    assert(fake_count("menu popup") == 1);
    teardown();
}

// ---- Events ---------------------------------------------------------------------

static void test_events(void)
{
    setup();
    put("\033]0;hello\a");
    assert(strcmp(title, "hello") == 0);
    put("\033]2;second title\033\\");
    assert(strcmp(title, "second title") == 0);
    // Longer than a window title: cut, whole code points.
    char big[200];
    strcpy(big, "\033]0;");
    for (int i = 0; i < 40; i++)
        strcat(big, "\xC3\xA9");   // 80 bytes
    strcat(big, "\a");
    put(big);
    assert(strlen(title) <= 63 && strlen(title) % 2 == 0 && strlen(title) > 40);
    put("\a");
    assert(bells == 1);
    fake_advance(100);
    flush();
    // The visual bell inverts the screen for 100 ms.
    put("z");
    repaint();
    log_has("c15 bg0 \"z\"");
    put("\a");
    repaint();
    log_has("c0 bg15 \"z\"");
    fake_advance(100);
    flush();
    repaint();
    log_has("c15 bg0 \"z\"");
    teardown();
}

static void test_errors(void)
{
    setup();
    ui_widget *label = ui_label_new(win, 0, 0, 10, 10, "x");
    assert(ui_term_write(label, "a", 1) == -1);
    assert(ui_term_set_colors(label, 1, 2) == -1);
    teardown();
}

// ---- Text theme (18.7.1b) ----

static void test_theme(void)
{
    setup();   // 7x14 font
    ui_text_theme t = { .bg = 1, .fg = 14, .link = 1, .heading = 1, .code_bg = 0, .dim = 8, .sel_bg = 4,
                        .sel_fg = 15, .bold = -1, .italic = -1, .margin = 5, .spacing = 2 };
    strcpy(t.font, "0");
    assert(ui_term_set_theme(term, &t) == 0);
    // Margin is the inset on all sides, spacing is added to the row.
    ui_size px = ui_term_pixels(term, 25, 80);
    assert(px.w == 80 * 7 + 10 + UI_SCROLL_SIZE && px.h == 25 * 16 + 10);
    put("hi");
    repaint();
    log_has("text 5,5 f0 c14 bg1 \"hi\"");
    assert(ui_term_set_theme(NULL, &t) == -1);
    assert(ui_term_set_theme(term, NULL) == 0);
    px = ui_term_pixels(term, 25, 80);
    assert(px.h == 25 * 14 + 10);   // spacing off; the margin stays as an inset
    teardown();
}

int main(void)
{
    test_theme();
    test_size();
    test_paint();
    test_bright();
    test_colors_table();
    test_default_colors();
    test_damage_only();
    test_strips();
    test_inset();
    test_attrs();
    test_scroll();
    test_cursor();
    test_cursor_config();
    test_unfocused();
    test_blink_text();
    test_keys();
    test_replies();
    test_events();
    test_errors();
    test_ring();
    test_scrollback();
    test_wheel();
    test_alt_screen();
    test_clear_scrollback();
    test_selection();
    test_selection_wrap_wide();
    test_double_click();
    test_selection_cleared();
    test_select_all();
    test_select_scrolled();
    test_paste();
    test_mouse_reports();
    test_click();
    test_menu();
    printf("test_ui_term: all passed\n");
    return 0;
}
