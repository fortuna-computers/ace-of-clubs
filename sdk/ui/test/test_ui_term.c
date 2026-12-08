// Host tests for the terminal widget (sdk/ui/term/, task 9.3a) against the
// fake window manager and the real libvterm. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_term.h"

#define HID_A 0x04
#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_F1 0x3A
#define HID_UP 0x52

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
    assert(px.w == 560 && px.h == 350);   // the 7x14 font
    // The widget is the size of its cells.
    int x, y, w, h;
    ui_widget_rect(term, &x, &y, &w, &h);
    assert(w == 280 && h == 140);
    // A resize to 10x40 cells' worth of pixels: whole cells, plus a strip.
    ui_widget_move(term, 0, 0, 7 * 20 + 3, 14 * 5 + 5);
    ui_term_size(term, &rows, &cols);
    assert(rows == 5 && cols == 20 && resized == 1);
    ui_widget_move(term, 0, 0, 7 * 20 + 6, 14 * 5);   // the same cells: nothing to report
    assert(resized == 1);
    // Text at the top left survives; the cell grid is the new one.
    put("hello");
    ui_widget_move(term, 0, 0, 7 * 10, 14 * 3);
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
    ui_widget_move(term, 0, 0, 7 * 10 + 4, 14 * 3 + 5);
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

int main(void)
{
    test_size();
    test_paint();
    test_bright();
    test_colors_table();
    test_default_colors();
    test_damage_only();
    test_strips();
    test_attrs();
    test_scroll();
    test_cursor();
    test_unfocused();
    test_blink_text();
    test_keys();
    test_replies();
    test_events();
    test_errors();
    printf("test_ui_term: all passed\n");
    return 0;
}
