// Host tests of the code editor widget (9.2.19a2) on the fake backend.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_internal.h"
#include "fake_backend.h"
#include "ui.h"
#include "ui_code.h"

#define HID_A 0x04
#define HID_F 0x09
#define HID_H 0x0B
#define HID_Y 0x1C
#define HID_Z 0x1D
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_SLASH 0x38
#define HID_LBRACKET 0x2F
#define HID_RBRACKET 0x30
#define HID_F3 0x3C
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_C 0x06
#define HID_V 0x19
#define HID_X 0x1B
#define HID_CHAR 0x10   // any key with a character

#define CTRL UI_MOD_CTRL
#define SHIFT UI_MOD_SHIFT

// The fake font is 7 x 14. The widget sits at (CX, CY); 10 rows fit; the
// text starts after the pad (3) and a 4-cell gutter.
#define CX 10
#define CY 10
#define CW 500
#define CH (10 * 14 + 6)
#define TX (3 + 4 * 7)
#define SIDE_MARGIN 4

static int changes, cursors, finds, replaces;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
    else if (event == UI_CODE_CURSOR)
        cursors++;
    else if (event == UI_CODE_FIND)
        finds++;
    else if (event == UI_CODE_REPLACE)
        replaces++;
}

static int ctrl_clicks;
static ui_code_pos ctrl_at;

static void on_ctrl_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_CODE_CTRL_CLICK);
    ctrl_at = *(const ui_code_pos *)arg;
    ctrl_clicks++;
}

static int activates;

static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    activates++;
}

static void reset_counts(void)
{
    changes = cursors = finds = replaces = 0;
}

static ui_widget *setup(const char *text)
{
    static bool inited;
    if (inited)
        ui_exit();   // the previous test's window goes
    inited = true;
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("C", 700, 400, 0);
    ui_widget *c = ui_code_new(win, CX, CY, CW, CH, 0);
    assert(c != NULL);
    assert(ui_on(c, UI_CHANGED, on_event, NULL) == 0);
    assert(ui_on(c, UI_CODE_CURSOR, on_event, NULL) == 0);
    assert(ui_on(c, UI_CODE_FIND, on_event, NULL) == 0);
    assert(ui_on(c, UI_CODE_REPLACE, on_event, NULL) == 0);
    assert(ui_widget_set_text(c, text) == 0);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(c) == 0);
    reset_counts();
    return c;
}

static void key(int hid, unsigned mods)
{
    fake_key(1, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, mods, false);
    assert(ui_dispatch() == 0);
}

static void type(const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            key(HID_ENTER, 0);
            continue;
        }
        fake_key(1, HID_CHAR, (uint32_t)(unsigned char)*s, 0, true);
        assert(ui_dispatch() == 0);
        fake_key(1, HID_CHAR, (uint32_t)(unsigned char)*s, 0, false);
        assert(ui_dispatch() == 0);
    }
}

static void text_is(ui_widget *c, const char *want)
{
    char *t = ui_code_text(c, NULL);
    assert(t != NULL);
    if (strcmp(t, want) != 0)
        fprintf(stderr, "text \"%s\", want \"%s\"\n", t, want);
    assert(strcmp(t, want) == 0);
    free(t);
}

static void cur_is(ui_widget *c, int line, int col)
{
    ui_code_pos p;
    assert(ui_code_cursor(c, &p) == 0);
    if (p.line != line || p.col != col)
        fprintf(stderr, "cursor %d:%d, want %d:%d\n", p.line, p.col, line, col);
    assert(p.line == line && p.col == col);
}

static void sel_is(ui_widget *c, int l0, int c0, int l1, int c1)
{
    ui_code_pos a, b;
    assert(ui_code_selection(c, &a, &b) == 0);
    if (a.line != l0 || a.col != c0 || b.line != l1 || b.col != c1)
        fprintf(stderr, "selection %d:%d-%d:%d, want %d:%d-%d:%d\n", a.line, a.col, b.line,
                b.col, l0, c0, l1, c1);
    assert(a.line == l0 && a.col == c0 && b.line == l1 && b.col == c1);
}

static code_view *view(ui_widget *c)
{
    return ui_widget_data(c);
}

// Window coordinates of the boundary before cell `cell` of view row `row`.
static int px(int cell) { return CX + TX + cell * 7; }
static int py(int row) { return CY + 3 + row * 14 + 7; }

static void click(int x, int y, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, x, y, true, mods);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void test_load(void)
{
    ui_widget *c = setup("one\r\ntwo\nthree");
    text_is(c, "one\ntwo\nthree");
    assert(ui_code_line_count(c) == 3);
    size_t len;
    assert(strcmp(ui_code_line(c, 1, &len), "two") == 0 && len == 3);
    errno = 0;
    assert(ui_code_line(c, 3, NULL) == NULL && errno == EINVAL);
    assert(ui_code_replaced(c) == 0);
    cur_is(c, 0, 0);
    assert(!ui_code_modified(c) && !ui_code_can_undo(c));
    assert(strcmp(ui_widget_text(c), "") == 0);
    // Program calls emit nothing.
    assert(ui_code_set_cursor(c, (ui_code_pos){ 9, 9 }) == 0);
    cur_is(c, 2, 5);
    assert(ui_code_insert(c, "!") == 0);
    text_is(c, "one\ntwo\nthree!");
    assert(ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 0, 3 }) == 0);
    sel_is(c, 0, 0, 0, 3);
    assert(changes == 0 && cursors == 0);
    assert(ui_code_modified(c) && ui_code_can_undo(c));
    assert(ui_code_set_modified(c, false) == 0 && !ui_code_modified(c));
    // Another widget is refused.
    ui_widget *l = ui_label_new(c->parent, 0, 0, 0, 0, "x");
    errno = 0;
    assert(ui_code_line_count(l) == -1 && errno == EINVAL);
    assert(ui_code_new(c->parent, 0, 0, 0, 0, 0x80) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_code_set_tabs(c, 0, true) == -1 && errno == EINVAL);
}

static void test_typing(void)
{
    ui_widget *c = setup("");
    type("ab");
    text_is(c, "ab");
    assert(changes == 2 && cursors == 2);
    key(HID_BACKSPACE, 0);
    text_is(c, "a");
    assert(changes == 3);
    key(HID_LEFT, 0);
    assert(changes == 3 && cursors == 4);
    key(HID_DELETE, 0);
    text_is(c, "");
    // Auto-indent: the line's leading blanks.
    type("  if x\n");
    text_is(c, "  if x\n  ");
    cur_is(c, 1, 2);
    type("y");
    text_is(c, "  if x\n  y");
    // Ctrl+Backspace: a word.
    ui_widget_set_text(c, "foo bar");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 7 });
    key(HID_BACKSPACE, CTRL);
    text_is(c, "foo ");
    // Read-only: no edits, Tab bubbles.
    ui_code_set_readonly(c, true);
    reset_counts();
    type("z");
    key(HID_BACKSPACE, 0);
    key(HID_TAB, 0);
    key(HID_ENTER, 0);
    text_is(c, "foo ");
    assert(changes == 0);
}

static void test_tabs(void)
{
    ui_widget *c = setup("ab");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    key(HID_TAB, 0);
    text_is(c, "a   b");   // to the next stop of 4
    key(HID_BACKSPACE, 0);
    text_is(c, "a  b");    // not leading: one character back
    ui_widget_set_text(c, "x");
    key(HID_TAB, 0);
    key(HID_TAB, 0);
    text_is(c, "        x");
    key(HID_BACKSPACE, 0);
    text_is(c, "    x");   // leading spaces: back to the previous stop
    cur_is(c, 0, 4);
    ui_code_set_tabs(c, 4, false);
    key(HID_TAB, 0);
    text_is(c, "    \tx");
    // Shift+Tab outdents the cursor's line.
    key(HID_TAB, SHIFT);
    text_is(c, "\tx");
    key(HID_TAB, SHIFT);
    text_is(c, "x");
    // Multi-line indent: one undo step, empty lines left alone.
    ui_code_set_tabs(c, 2, true);
    ui_widget_set_text(c, "a\n\nb\nc");
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 3, 0 });
    key(HID_TAB, 0);
    text_is(c, "  a\n\n  b\nc");
    sel_is(c, 0, 0, 3, 0);
    key(HID_TAB, SHIFT);
    text_is(c, "a\n\nb\nc");
    key(HID_Z, CTRL);
    text_is(c, "  a\n\n  b\nc");
    key(HID_Z, CTRL);
    text_is(c, "a\n\nb\nc");
    assert(!ui_code_can_undo(c));
    // Tab widths change cells: a tab at cell 0 is 2 wide now.
    ui_widget_set_text(c, "\tx");
    assert(code__cell_of(view(c), 0, 1) == 2);
    assert(code__col_at(view(c), 0, 1, false) == 0);
    assert(code__col_at(view(c), 0, 1, true) == 1);
    assert(code__col_at(view(c), 0, 2, true) == 1);
}

static void test_moves(void)
{
    ui_widget *c = setup("    foo\nab\n\tlong line here");
    // Smart Home.
    ui_code_set_cursor(c, (ui_code_pos){ 0, 6 });
    key(HID_HOME, 0);
    cur_is(c, 0, 4);
    key(HID_HOME, 0);
    cur_is(c, 0, 0);
    key(HID_HOME, 0);
    cur_is(c, 0, 4);
    key(HID_END, 0);
    cur_is(c, 0, 7);
    // Up/Down keep the goal cell across a short line and a tab.
    key(HID_DOWN, 0);
    cur_is(c, 1, 2);
    key(HID_DOWN, 0);
    cur_is(c, 2, 4);   // cell 7: '\t' is cells 0-3, then "lon" → byte 4
    key(HID_UP, 0);
    key(HID_UP, 0);
    cur_is(c, 0, 7);
    // Shift extends; a plain Left collapses to the start.
    key(HID_LEFT, SHIFT);
    key(HID_LEFT, SHIFT);
    sel_is(c, 0, 5, 0, 7);
    key(HID_LEFT, 0);
    cur_is(c, 0, 5);
    sel_is(c, 0, 5, 0, 5);
    key(HID_END, CTRL);
    cur_is(c, 2, 15);
    key(HID_HOME, CTRL | SHIFT);
    sel_is(c, 0, 0, 2, 15);
    key(HID_A, CTRL);
    sel_is(c, 0, 0, 2, 15);
    // Word moves.
    ui_code_set_cursor(c, (ui_code_pos){ 2, 1 });
    key(HID_RIGHT, CTRL);
    cur_is(c, 2, 6);   // as the text field: past the blanks to the next word
}

static void test_paging(void)
{
    char *s = malloc(100 * 4 + 1), *d = s;
    for (int i = 0; i < 100; i++)
        d += sprintf(d, "%c%s", 'a' + i % 26, i < 99 ? "\n" : "");
    ui_widget *c = setup(s);
    free(s);
    code_view *v = view(c);
    key(HID_PAGEDOWN, 0);
    cur_is(c, 9, 0);
    assert(v->top == 9);
    key(HID_PAGEDOWN, 0);
    cur_is(c, 18, 0);
    assert(v->top == 18);
    key(HID_PAGEUP, 0);
    cur_is(c, 9, 0);
    assert(v->top == 9);
    key(HID_END, CTRL);
    assert(v->top == 90);
    // The wheel scrolls 3 lines.
    fake_clear();
    fake_press(1, FC_BUTTON_WHEEL_UP, px(1), py(1), true);
    assert(ui_dispatch() == 0);
    assert(v->top == 87);
    assert(fake_count("scroll 0,-") == 1);   // 16.28e: three lines up, the gutter with them
    // The gutter grows at line 1000.
    assert(code__gutter_w(c, v) == 4 * 7);
    char *big = malloc(1000 * 2 + 1);
    for (int i = 0; i < 1000; i++) {
        big[2 * i] = 'x';
        big[2 * i + 1] = '\n';
    }
    big[1999] = '\0';
    ui_widget_set_text(c, big);
    assert(ui_code_line_count(c) == 1000);
    assert(code__gutter_w(c, v) == 5 * 7);
    ui_widget_set_text(c, big + 2);
    assert(code__gutter_w(c, v) == 4 * 7);
    free(big);
}

static void test_hscroll(void)
{
    ui_widget *c = setup("");
    code_view *v = view(c);
    int vc = code__vis_cells(c, v);
    assert(vc == (CW - 2 - 16 - TX) / 7);
    assert(!v->hshown);
    for (int i = 0; i < vc - 1; i++)
        type("x");
    assert(v->left == 0 && !v->hshown);   // fits: the cursor at the right edge
    type("x");
    assert(v->hshown && v->left == SIDE_MARGIN + 1);   // 4 cells kept to the right edge
    key(HID_LEFT, 0);
    assert(v->left == SIDE_MARGIN + 1);
    key(HID_HOME, 0);
    assert(v->left == 0);
}

static void test_clipboard(void)
{
    ui_widget *c = setup("hello\nworld");
    ui_code_select(c, (ui_code_pos){ 0, 3 }, (ui_code_pos){ 1, 2 });
    key(HID_C, CTRL);
    assert(strcmp(fake_clip(), "lo\nwo") == 0);
    key(HID_X, CTRL);
    text_is(c, "helrld");
    assert(changes == 1);
    key(HID_END, 0);
    key(HID_V, CTRL);
    text_is(c, "helrldlo\nwo");
    cur_is(c, 1, 2);
    key(HID_Z, CTRL);
    text_is(c, "helrld");
    key(HID_Y, CTRL);
    text_is(c, "helrldlo\nwo");
    key(HID_Z, CTRL);
    key(HID_Z, CTRL | SHIFT);
    text_is(c, "helrldlo\nwo");
    ui_code_set_readonly(c, true);
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 0, 3 });
    key(HID_X, CTRL);
    text_is(c, "helrldlo\nwo");
    key(HID_C, CTRL);
    assert(strcmp(fake_clip(), "hel") == 0);
}

static void test_mouse(void)
{
    ui_widget *c = setup("hello world\n\tx\nlast");
    click(px(2) + 2, py(0), 0);
    cur_is(c, 0, 2);
    click(px(3) - 2, py(0), 0);   // rounds to the nearest boundary
    cur_is(c, 0, 3);
    click(px(5), py(0), SHIFT);
    sel_is(c, 0, 3, 0, 5);
    click(px(3), py(1), 0);        // inside the tab (cells 0-3): nearest is its end
    cur_is(c, 1, 1);
    click(px(1), py(1), 0);
    cur_is(c, 1, 0);
    click(px(1), py(8), 0);        // below the last line: its end
    cur_is(c, 2, 4);
    // Ctrl+click without a callback is a plain click (a drag still selects).
    click(px(4), py(0), CTRL);
    cur_is(c, 0, 4);
    // With one: the cursor moves, no selection, one event with the position.
    assert(ui_on(c, UI_CODE_CTRL_CLICK, on_ctrl_click, NULL) == 0);
    click(px(2), py(0), SHIFT);
    sel_is(c, 0, 2, 0, 4);
    click(px(7), py(0), CTRL);
    cur_is(c, 0, 7);
    assert(ctrl_clicks == 1 && ctrl_at.line == 0 && ctrl_at.col == 7);
    fake_move(1, px(9), py(0), 0);   // no drag after it
    assert(ui_dispatch() == 0);
    cur_is(c, 0, 7);
    click(px(3), py(0), CTRL | SHIFT);   // Shift+Ctrl extends: not a Ctrl+click
    assert(ctrl_clicks == 1);
    // Ctrl+gutter click still selects the line and emits nothing.
    fake_press_mods(1, UI_BUTTON_LEFT, CX + 6, py(1), true, CTRL);
    assert(ui_dispatch() == 0);
    sel_is(c, 1, 0, 2, 0);
    fake_press(1, UI_BUTTON_LEFT, CX + 6, py(1), false);
    assert(ui_dispatch() == 0);
    assert(ctrl_clicks == 1);
    assert(ui_on(c, UI_CODE_CTRL_CLICK, NULL, NULL) == 0);
    // Double-click selects a word; a drag extends by words.
    fake_press_double(1, UI_BUTTON_LEFT, px(7), py(0));
    assert(ui_dispatch() == 0);
    sel_is(c, 0, 6, 0, 11);
    fake_press(1, UI_BUTTON_LEFT, px(7), py(0), false);
    assert(ui_dispatch() == 0);
    // Gutter click: the whole line; a drag: lines.
    reset_counts();
    fake_press(1, UI_BUTTON_LEFT, CX + 6, py(0), true);
    assert(ui_dispatch() == 0);
    sel_is(c, 0, 0, 1, 0);
    fake_move(1, CX + 6, py(2), 1);
    assert(ui_dispatch() == 0);
    sel_is(c, 0, 0, 2, 4);
    fake_press(1, UI_BUTTON_LEFT, CX + 6, py(2), false);
    assert(ui_dispatch() == 0);
    assert(cursors == 2 && changes == 0);
    // A plain drag.
    fake_press(1, UI_BUTTON_LEFT, px(1), py(0), true);
    assert(ui_dispatch() == 0);
    fake_move(1, px(4), py(2), 1);
    assert(ui_dispatch() == 0);
    sel_is(c, 0, 1, 2, 4);
    fake_press(1, UI_BUTTON_LEFT, px(4), py(2), false);
    assert(ui_dispatch() == 0);
}

static void brackets_at(ui_widget *c, int col, int a, int b)
{
    ui_code_set_cursor(c, (ui_code_pos){ 0, col });
    code_view *v = view(c);
    if (a < 0) {
        assert(!v->brackets_found);
        return;
    }
    if (!v->brackets_found || v->br_a.col != a || v->br_b.col != b)
        fprintf(stderr, "at %d: brackets %d %d,%d, want %d,%d\n", col, v->brackets_found,
                v->br_a.col, v->br_b.col, a, b);
    assert(v->brackets_found && v->br_a.col == a && v->br_b.col == b);
}

static void test_brackets(void)
{
    //                 0123456789012
    ui_widget *c = setup("f(a[1], {b})");
    brackets_at(c, 0, -1, -1);
    brackets_at(c, 1, 1, 11);    // before '('
    brackets_at(c, 2, 1, 11);    // after '('
    brackets_at(c, 3, 3, 5);     // '['
    brackets_at(c, 5, 3, 5);     // ']'
    brackets_at(c, 8, 8, 10);    // '{'
    brackets_at(c, 10, 8, 10);   // '}'
    brackets_at(c, 11, 1, 11);   // ')'
    brackets_at(c, 12, 1, 11);   // after ')'
    ui_widget_set_text(c, "(a\nb(c)\n)");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    code_view *v = view(c);
    assert(v->brackets_found && v->br_b.line == 2 && v->br_b.col == 0);
    ui_widget_set_text(c, "x(y");
    brackets_at(c, 1, -1, -1);   // unmatched: no box
    brackets_at(c, 2, -1, -1);
}

static void test_find(void)
{
    ui_widget *c = setup("foo bar foo\nFOO food");
    key(HID_F, CTRL);
    key(HID_H, CTRL);
    assert(finds == 1 && replaces == 1);
    assert(ui_code_find_again(c, false) == 0);   // no needle yet
    assert(ui_code_find(c, "foo", 0) == 1);
    sel_is(c, 0, 0, 0, 3);
    assert(ui_code_find_again(c, false) == 1);
    sel_is(c, 0, 8, 0, 11);
    reset_counts();
    key(HID_F3, 0);
    sel_is(c, 1, 4, 1, 7);
    assert(cursors == 1);
    key(HID_F3, SHIFT);
    sel_is(c, 0, 8, 0, 11);
    assert(ui_code_find(c, "foo", UI_CODE_WORD | UI_CODE_ICASE) == 1);
    sel_is(c, 0, 8, 0, 11);
    assert(ui_code_find_again(c, false) == 1);
    sel_is(c, 1, 0, 1, 3);
    assert(ui_code_find(c, "nothing", 0) == 0);
    errno = 0;
    assert(ui_code_find(c, "", 0) == -1 && errno == EINVAL);
    // Replace: the selected match, then on to the next.
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    assert(ui_code_find(c, "foo", 0) == 1);
    assert(ui_code_replace(c, "X") == 1);
    text_is(c, "X bar foo\nFOO food");
    sel_is(c, 0, 6, 0, 9);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    assert(ui_code_replace(c, "Y") == 1);   // not on a match: only finds
    text_is(c, "X bar foo\nFOO food");
    assert(ui_code_replace_all(c, "foo", "zz", UI_CODE_ICASE) == 3);
    text_is(c, "X bar zz\nzz zzd");
    assert(ui_code_undo(c) == 1);
    text_is(c, "X bar foo\nFOO food");
    assert(changes == 0);
}

static void test_ctrl_enter(void)
{
    ui_widget *c = setup("a");
    key(HID_ENTER, CTRL);   // no UI_ACTIVATE callback: bubbles, nothing changes
    text_is(c, "a");
    // Ctrl+Tab bubbles too.
    key(HID_TAB, CTRL);
    text_is(c, "a");
    assert(ui_on(c, UI_ACTIVATE, on_activate, NULL) == 0);
    key(HID_ENTER, CTRL);
    assert(activates == 1);
    text_is(c, "a");
}

static void test_paint(void)
{
    ui_widget *c = setup("f(x)\n\tline two\n");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    fake_clear();
    fake_expose(1, 0, 0, 700, 400);
    assert(ui_dispatch() == 0);
    assert(fake_count("f(x)") >= 1);
    assert(fake_count("    line two") >= 1);
    ui_widget *n = ui_code_new(c->parent, 0, 200, 0, 0, UI_CODE_NO_LINE_NUMBERS);
    assert(n != NULL);
    assert(n->w == 3 + 80 * 7 + 2 + 16 && n->h == 25 * 14 + 6);
    assert(c->parent != NULL);
}

// ---- Highlighting (9.2.19b) ----

static void test_language(void)
{
    ui_widget *c = setup("local x = \"a(\"");
    assert(ui_code_language(c) == NULL);
    assert(ui_code_set_language(c, "cobol") == -1 && errno == EINVAL);
    assert(ui_code_language(c) == NULL);
    assert(ui_code_set_language(c, "lua") == 0);
    assert(strcmp(ui_code_language(c), "lua") == 0);
    assert(ui_code_set_language(c, "c") == 0 && strcmp(ui_code_language(c), "c") == 0);
    assert(ui_code_set_language(c, "markdown") == 0);
    assert(ui_code_set_language(c, NULL) == 0 && ui_code_language(c) == NULL);
    assert(ui_code_set_class_color(c, UI_CODE_CLASS_COUNT, 1) == -1 && errno == EINVAL);
    assert(ui_code_set_class_color(c, UI_CODE_KEYWORD, 16) == -1 && errno == EINVAL);
    assert(ui_code_set_class_color(c, UI_CODE_KEYWORD, 5) == 0);
    assert(ui_code_set_class_style(c, UI_CODE_KEYWORD, false) == 0);
    assert(ui_code_set_class_style(c, UI_CODE_CLASS_COUNT, true) == -1);
}

static void test_bracket_skip(void)
{
    //                 0123456789
    ui_widget *c = setup("f(\"a)\", b)");
    code_view *v = view(c);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    assert(v->brackets_found && v->br_b.col == 4);    // no language: the ')' in the string counts
    assert(ui_code_set_language(c, "lua") == 0);
    assert(v->brackets_found && v->br_b.col == 9);
    ui_widget_set_text(c, "( -- )\n)");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    assert(v->brackets_found && v->br_b.line == 1);
    ui_widget_set_text(c, "(\n```\n)\n```\n)");
    assert(ui_code_set_language(c, "markdown") == 0);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    assert(v->brackets_found && v->br_b.line == 4);
}

static void test_rescan(void)
{
    ui_widget *c = setup("a\nb\nc\n");
    code_view *v = view(c);
    assert(ui_code_set_language(c, "lua") == 0);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    assert(code_syn_class_at(v->syn, v->buf, (ui_code_pos){ 3, 0 }) == UI_CODE_NORMAL);
    type("--[[");   // a long comment opens: the lines below change class
    ui_code_set_cursor(c, (ui_code_pos){ 3, 0 });
    assert(code_syn_class_at(v->syn, v->buf, (ui_code_pos){ 2, 0 }) == UI_CODE_COMMENT);
    // a thousand lines, one edit in the middle: a few lines, not the text
    char *big = malloc(10000 * 8);
    size_t n = 0;
    for (int i = 0; i < 1000; i++)
        n += (size_t)sprintf(big + n, "x = %d\n", i);
    ui_widget_set_text(c, big);
    free(big);
    code_syn_class_at(v->syn, v->buf, (ui_code_pos){ 999, 0 });
    unsigned long before = code_syn_scanned(v->syn);
    ui_code_set_cursor(c, (ui_code_pos){ 500, 0 });
    type("local ");
    code_syn_class_at(v->syn, v->buf, (ui_code_pos){ 999, 0 });
    // (the fold regions are re-read after each of the six keys: one line each)
    assert(code_syn_scanned(v->syn) - before <= 2 * 6);
}

static void test_toggle_comment(void)
{
    ui_widget *c = setup("a\n  b\n\nc");
    // no language: nothing
    assert(ui_code_toggle_comment(c) == 0);
    text_is(c, "a\n  b\n\nc");
    assert(ui_code_set_language(c, "lua") == 0);
    // the cursor's line
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    key(HID_SLASH, CTRL);
    text_is(c, "-- a\n  b\n\nc");
    assert(changes == 1);
    ui_code_pos p;
    ui_code_cursor(c, &p);
    assert(p.line == 0 && p.col == 4);
    key(HID_SLASH, CTRL);
    text_is(c, "a\n  b\n\nc");
    // a selection: mixed lines get commented at the least indent; blank lines stay
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 3, 1 });
    key(HID_SLASH, CTRL);
    text_is(c, "-- a\n--   b\n\n-- c");
    ui_code_pos a, b;
    ui_code_selection(c, &a, &b);
    assert(a.line == 0 && b.line == 3);
    // one undo step
    ui_code_undo(c);
    text_is(c, "a\n  b\n\nc");
    ui_code_redo(c);
    text_is(c, "-- a\n--   b\n\n-- c");
    // all commented: uncomment
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 3, 1 });
    assert(ui_code_toggle_comment(c) == 0);
    text_is(c, "a\n  b\n\nc");
    // a selection ending at column 0 leaves that line alone
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 1, 0 });
    ui_code_toggle_comment(c);
    text_is(c, "-- a\n  b\n\nc");
    // partly commented lines: comment them all
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 1, 2 });
    ui_code_toggle_comment(c);
    text_is(c, "-- -- a\n--   b\n\nc");
    // C: "// ", and the bare "//" with no space comes off too
    ui_widget_set_text(c, "int x;\n//y");
    assert(ui_code_set_language(c, "c") == 0);
    ui_code_select(c, (ui_code_pos){ 1, 0 }, (ui_code_pos){ 1, 3 });
    ui_code_toggle_comment(c);
    text_is(c, "int x;\ny");
    // blank only, markdown, read-only
    ui_widget_set_text(c, "\n\n");
    ui_code_select(c, (ui_code_pos){ 0, 0 }, (ui_code_pos){ 2, 0 });
    assert(ui_code_toggle_comment(c) == 0);
    text_is(c, "\n\n");
    ui_widget_set_text(c, "x");
    assert(ui_code_set_language(c, "markdown") == 0);
    ui_code_toggle_comment(c);
    text_is(c, "x");
    assert(ui_code_set_language(c, "lua") == 0);
    ui_code_set_readonly(c, true);
    reset_counts();
    key(HID_SLASH, CTRL);
    text_is(c, "x");
    assert(changes == 0);
}

static void test_highlight_paint(void)
{
    ui_widget *c = setup("local x = 1 -- hi");
    assert(ui_code_set_language(c, "lua") == 0);
    fake_clear();
    fake_expose(1, 0, 0, 700, 400);
    assert(ui_dispatch() == 0);
    assert(fake_count("local") >= 1);    // the keyword is its own run
    assert(fake_count("-- hi") >= 1);
    assert(fake_count("local x = 1 -- hi") == 0);
    assert(ui_code_set_language(c, NULL) == 0);
    fake_clear();
    fake_expose(1, 0, 0, 700, 400);
    assert(ui_dispatch() == 0);
    assert(fake_count("local x = 1 -- hi") >= 1);
}


// ---- Folding (9.2.19d) ----

#define FOLD_LUA "function a()\n  x = 1\n  y = 2\nend\nlocal z = 3\nfunction b()\n  w = 4\nend\nlast = 5"

static void test_fold(void)
{
    ui_widget *c = setup(FOLD_LUA);
    code_view *v = view(c);
    // no language: nothing to fold
    errno = 0;
    assert(ui_code_fold(c, 0, true) == -1 && errno == ENOENT);
    assert(ui_code_set_language(c, "lua") == 0);
    assert(!ui_code_folded(c, 0) && code__rows(v) == 9);
    errno = 0;
    assert(ui_code_fold(c, 1, true) == -1 && errno == ENOENT);
    // fold the first function: three lines hide, the cursor on line 2 moves to line 0
    ui_code_set_cursor(c, (ui_code_pos){ 2, 3 });
    assert(ui_code_fold(c, 0, true) == 0 && ui_code_folded(c, 0));
    assert(code__rows(v) == 6);
    cur_is(c, 0, 3);
    // Down skips the hidden lines
    key(HID_DOWN, 0);
    cur_is(c, 4, 3);
    key(HID_UP, 0);
    cur_is(c, 0, 3);
    // the gutter box: with the language the gutter has a 12 px column after the digits
    ui_code_fold_all(c, false);
    assert(code__rows(v) == 9);
    int bx = CX + 3 + 3 * 7 + 6, by = CY + 3 + 7;   // the box of line 0
    click(bx, by, 0);
    assert(ui_code_folded(c, 0) && code__rows(v) == 6);
    click(bx, by, 0);
    assert(!ui_code_folded(c, 0) && code__rows(v) == 9);
    click(bx, CY + 3 + 14 + 7, 0);   // line 1 has no box: a gutter click selects the line
    assert(!ui_code_folded(c, 0));
    // keys: Ctrl+Shift+[ folds the region around the cursor, ] unfolds
    ui_code_set_cursor(c, (ui_code_pos){ 6, 2 });
    key(HID_LBRACKET, CTRL | SHIFT);
    assert(ui_code_folded(c, 5) && code__rows(v) == 7);
    cur_is(c, 5, 2);
    key(HID_RBRACKET, CTRL | SHIFT);
    assert(!ui_code_folded(c, 5) && code__rows(v) == 9);
    // fold all, then a program move into a fold opens it
    assert(ui_code_fold_all(c, true) == 0 && code__rows(v) == 4);
    ui_code_set_cursor(c, (ui_code_pos){ 1, 0 });
    assert(!ui_code_folded(c, 0) && ui_code_folded(c, 5));
    cur_is(c, 1, 0);
    // find opens the fold around its match
    assert(ui_code_find(c, "w = 4", 0) == 1);
    assert(!ui_code_folded(c, 5));
    // typing on a folded first line keeps the fold; the marker line is the same row
    ui_code_fold(c, 5, true);
    ui_code_set_cursor(c, (ui_code_pos){ 5, 12 });
    type("x");
    assert(ui_code_folded(c, 5));
    // an edit below shifts it
    ui_code_set_cursor(c, (ui_code_pos){ 4, 0 });
    key(HID_ENTER, 0);
    assert(ui_code_folded(c, 6) && !ui_code_folded(c, 5));
    // selecting into a fold opens it; so does an undo that edits inside one
    ui_widget_set_text(c, FOLD_LUA);
    assert(ui_code_fold(c, 0, true) == 0);
    ui_code_select(c, (ui_code_pos){ 2, 2 }, (ui_code_pos){ 2, 3 });
    assert(!ui_code_folded(c, 0));
    ui_code_insert(c, "Q");
    assert(ui_code_fold(c, 0, true) == 0 && ui_code_folded(c, 0));
    assert(ui_code_undo(c) == 1);
    assert(!ui_code_folded(c, 0));
    cur_is(c, 2, 3);
    // the language going away takes the regions along
    ui_code_fold(c, 0, true);
    assert(ui_code_set_language(c, NULL) == 0);
    assert(!ui_code_folded(c, 0) && code__rows(v) == 9);
}

// ---- Options at run time (9.5d) ----

static void test_options(void)
{
    ui_widget *c = setup("  f(x)\n");
    code_view *v = view(c);
    assert(ui_code_options(c) == 0);
    int g_all = code__gutter_w(c, v);
    // unknown bits
    errno = 0;
    assert(ui_code_set_options(c, 0x10) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_code_new(c->parent, 0, 0, 0, 0, 0x10) == NULL && errno == EINVAL);
    assert(ui_code_options(c) == 0);
    // creation with every flag
    unsigned all = UI_CODE_NO_LINE_NUMBERS | UI_CODE_NO_AUTO_INDENT | UI_CODE_NO_BRACKETS
                   | UI_CODE_NO_FOLDING;
    ui_widget *n = ui_code_new(c->parent, 0, 200, 0, 0, all);
    assert(n != NULL && ui_code_options(n) == all);
    // line numbers: the gutter goes away and comes back
    assert(ui_code_set_options(c, UI_CODE_NO_LINE_NUMBERS) == 0);
    assert(ui_code_options(c) == UI_CODE_NO_LINE_NUMBERS);
    assert(code__gutter_w(c, v) == 0);
    assert(ui_code_set_options(c, 0) == 0 && code__gutter_w(c, v) == g_all);
    // with a language the fold column stays when only the numbers go
    assert(ui_code_set_language(c, "lua") == 0);
    int g_lang = code__gutter_w(c, v);
    assert(ui_code_set_options(c, UI_CODE_NO_LINE_NUMBERS) == 0);
    assert(code__gutter_w(c, v) == 7 + CODE_FOLD_W && code__fold_x(c, v) >= 0);
    assert(ui_code_set_options(c, UI_CODE_NO_LINE_NUMBERS | UI_CODE_NO_FOLDING) == 0);
    assert(code__gutter_w(c, v) == 0 && code__fold_x(c, v) < 0);
    assert(ui_code_set_options(c, UI_CODE_NO_FOLDING) == 0);
    assert(code__gutter_w(c, v) == g_lang - CODE_FOLD_W && code__fold_x(c, v) < 0);
    assert(ui_code_set_options(c, 0) == 0 && code__gutter_w(c, v) == g_lang);
    // auto-indent
    ui_code_set_cursor(c, (ui_code_pos){ 0, 6 });
    key(HID_ENTER, 0);
    text_is(c, "  f(x)\n  \n");
    assert(ui_code_set_options(c, UI_CODE_NO_AUTO_INDENT) == 0);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 6 });
    key(HID_ENTER, 0);
    text_is(c, "  f(x)\n\n  \n");
    // brackets
    ui_widget_set_text(c, "(a)");
    ui_code_set_cursor(c, (ui_code_pos){ 0, 1 });
    assert(v->brackets_found);
    assert(ui_code_set_options(c, UI_CODE_NO_BRACKETS) == 0 && !v->brackets_found);
    ui_code_set_cursor(c, (ui_code_pos){ 0, 0 });
    assert(!v->brackets_found);
    assert(ui_code_set_options(c, 0) == 0 && v->brackets_found);
    // folding off opens every fold, the keys and the API stop
    ui_widget_set_text(c, FOLD_LUA);
    assert(ui_code_fold(c, 0, true) == 0 && code__rows(v) == 6);
    assert(ui_code_set_options(c, UI_CODE_NO_FOLDING) == 0);
    assert(!ui_code_folded(c, 0) && code__rows(v) == 9);
    errno = 0;
    assert(ui_code_fold(c, 0, true) == -1 && errno == ENOTSUP);
    errno = 0;
    assert(ui_code_fold_all(c, true) == -1 && errno == ENOTSUP);
    ui_code_set_cursor(c, (ui_code_pos){ 6, 2 });
    key(HID_LBRACKET, CTRL | SHIFT);
    assert(code__rows(v) == 9);
    assert(ui_code_set_options(c, 0) == 0 && code__rows(v) == 9);
    assert(ui_code_fold(c, 0, true) == 0 && code__rows(v) == 6);
}

static void test_fold_md_c(void)
{
    ui_widget *c = setup("# A\ntext\n## B\nmore\n# C\nlast");
    code_view *v = view(c);
    assert(ui_code_set_language(c, "markdown") == 0);
    assert(ui_code_fold(c, 0, true) == 0 && code__rows(v) == 3);
    assert(ui_code_fold(c, 2, true) == 0 && code__rows(v) == 3);   // inside A: already hidden
    assert(ui_code_fold(c, 0, false) == 0 && code__rows(v) == 5);   // B stays folded
    assert(ui_code_folded(c, 2));
    // vertical bar counts rows
    assert(v->vbar_set[0] == 5);
    c = setup("int f(void)\n{\n  return 0;\n}\n/* a\n b */\n");
    v = view(c);
    assert(ui_code_set_language(c, "c") == 0);
    assert(ui_code_fold_all(c, true) == 0 && code__rows(v) == 3);   // f, the comment, the last empty line
    assert(ui_code_folded(c, 0) && ui_code_folded(c, 4));
}


// ---- vi mode (9.2.19c3) ----

#define HID_ESC 0x29

static int vi_status_n, vi_cmd_n;
static ui_code_vi_mode vi_mode_seen;
static char vi_cmdline_seen[64], vi_msg_seen[96], vi_command[64];

static void on_vi(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    if (event == UI_CODE_VI_STATUS) {
        const ui_code_vi_info *st = arg;
        vi_status_n++;
        vi_mode_seen = st->mode;
        snprintf(vi_cmdline_seen, sizeof vi_cmdline_seen, "%s", st->cmdline);
        snprintf(vi_msg_seen, sizeof vi_msg_seen, "%s", st->message);
    } else if (event == UI_CODE_COMMAND) {
        vi_cmd_n++;
        snprintf(vi_command, sizeof vi_command, "%s", (const char *)arg);
    }
}

static ui_widget *vi_setup(const char *text, bool command_cb)
{
    ui_widget *c = setup(text);
    vi_status_n = vi_cmd_n = 0;
    vi_mode_seen = UI_CODE_VI_INSERT;
    vi_cmdline_seen[0] = vi_msg_seen[0] = vi_command[0] = '\0';
    assert(ui_on(c, UI_CODE_VI_STATUS, on_vi, NULL) == 0);
    if (command_cb)
        assert(ui_on(c, UI_CODE_COMMAND, on_vi, NULL) == 0);
    assert(!ui_code_vi(c));
    assert(ui_code_set_vi(c, true) == 0);
    assert(ui_code_vi(c));
    return c;
}

static void test_vi_basic(void)
{
    ui_widget *c = vi_setup("hello world\nsecond line\nthird", true);
    assert(vi_status_n == 1 && vi_mode_seen == UI_CODE_VI_NORMAL);   // set_vi fires it
    type("w");
    cur_is(c, 0, 6);
    type("i");
    assert(vi_mode_seen == UI_CODE_VI_INSERT);
    type("XY");
    text_is(c, "hello XYworld\nsecond line\nthird");
    assert(changes == 2);
    key(HID_ESC, 0);
    assert(vi_mode_seen == UI_CODE_VI_NORMAL);
    cur_is(c, 0, 7);   // one left of the insert point
    type("dd");
    text_is(c, "second line\nthird");
    key(HID_Z, CTRL);   // Ctrl+Z is u
    text_is(c, "hello XYworld\nsecond line\nthird");
    key(HID_Y, CTRL);   // Ctrl+Y is redo
    text_is(c, "second line\nthird");
    type(":5");
    assert(vi_mode_seen == UI_CODE_VI_CMDLINE && strcmp(vi_cmdline_seen, ":5") == 0);
    key(HID_ENTER, 0);
    cur_is(c, 1, 0);
    assert(vi_mode_seen == UI_CODE_VI_NORMAL && vi_cmdline_seen[0] == '\0');
    assert(vi_cmd_n == 0);
    type(":w");
    key(HID_ENTER, 0);
    assert(vi_cmd_n == 1 && strcmp(vi_command, "w") == 0);
    assert(vi_mode_seen == UI_CODE_VI_NORMAL && vi_cmdline_seen[0] == '\0');
    ui_code_vi_info st;
    assert(ui_code_vi_status(c, &st) == 0 && st.mode == UI_CODE_VI_NORMAL);
    ui_code_pos before;
    ui_code_cursor(c, &before);
    key(HID_TAB, CTRL);   // bubbles: not ours
    cur_is(c, before.line, before.col);
}

static void test_vi_no_command_callback(void)
{
    ui_widget *c = vi_setup("abc", false);
    type(":w");
    key(HID_ENTER, 0);
    assert(vi_cmd_n == 0);
    assert(strcmp(vi_msg_seen, "Not an editor command: w") == 0);
    assert(vi_mode_seen == UI_CODE_VI_NORMAL);
    (void)c;
}

static void test_vi_clipboard(void)
{
    ui_widget *c = vi_setup("one\ntwo\n", true);
    type("yy");
    assert(strcmp(fake_clip(), "one\n") == 0 || strcmp(fake_clip(), "one") == 0);
    fake_clip_put(0, "FOREIGN");   // another client sets the clipboard
    type("p");
    char *t = ui_code_text(c, NULL);
    assert(strstr(t, "FOREIGN") != NULL);
    free(t);
    type("u");
    type("yw");
    type("$p");   // our own text: the register is used
    t = ui_code_text(c, NULL);
    assert(strstr(t, "FOREIGN") == NULL);
    free(t);
}

static void test_vi_esc_and_visual(void)
{
    ui_widget *c = vi_setup("abcdef\nxyz", true);
    key(HID_ESC, 0);   // consumed: nothing else sees it
    assert(vi_mode_seen == UI_CODE_VI_NORMAL);
    type("vl");
    assert(vi_mode_seen == UI_CODE_VI_VISUAL);
    sel_is(c, 0, 0, 0, 2);   // the cursor's character is in
    type("d");
    text_is(c, "cdef\nxyz");
    type("V");
    assert(vi_mode_seen == UI_CODE_VI_VISUAL_LINE);
    sel_is(c, 0, 0, 0, 4);
    key(HID_ESC, 0);
    // fold keys do not break things when there is no language
    type("zc");
    type("zR");
    // vi off: normal editing again
    assert(ui_code_set_vi(c, false) == 0);
    assert(vi_mode_seen == UI_CODE_VI_NORMAL && vi_cmdline_seen[0] == '\0');
    type("Q");
    text_is(c, "Qcdef\nxyz");
}

static void test_vi_paint_mouse(void)
{
    ui_widget *c = vi_setup("hello\nworld", true);
    fake_clear();
    fake_expose(1, 0, 0, 700, 400);
    assert(ui_dispatch() == 0);
    assert(fake_count("hello") >= 1);
    click(px(3) + 1, py(0), 0);   // a click puts the cursor on the character
    cur_is(c, 0, 3);
    click(px(30), py(0), 0);   // past the end: the last character
    cur_is(c, 0, 4);
    fake_press_double(1, UI_BUTTON_LEFT, px(1) + 1, py(1));
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, px(1) + 1, py(1), false);
    assert(ui_dispatch() == 0);
    assert(vi_mode_seen == UI_CODE_VI_VISUAL);
    sel_is(c, 1, 0, 1, 5);
    key(HID_ESC, 0);
}

static void test_vi_readme(void)
{
    ui_widget *c = vi_setup("a\nb", true);
    ui_code_set_vi(c, false);
    ui_code_set_vi(c, true);
    type("A");
    type("!");
    ui_code_set_vi(c, false);   // an open insert session ends cleanly
    text_is(c, "a!\nb");
    assert(ui_code_undo(c) == 1);
}

// A handler that turns vi off while the key is still being handled (review
// 16.10 §6.7): the vi host is freed under the key's own status update.
static void vi_off(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_code_set_vi(w, false);
}

static void test_vi_off_in_handler(void)
{
    ui_widget *c = vi_setup("abc", true);
    assert(ui_on(c, UI_CHANGED, vi_off, NULL) == 0);
    type("x");
    assert(!ui_code_vi(c));
    text_is(c, "bc");
    c = vi_setup("abc", false);
    assert(ui_on(c, UI_CODE_COMMAND, vi_off, NULL) == 0);
    type(":q\n");
    assert(!ui_code_vi(c));
    text_is(c, "abc");
}

int main(void)
{
    test_load();
    test_typing();
    test_tabs();
    test_moves();
    test_paging();
    test_hscroll();
    test_clipboard();
    test_mouse();
    test_brackets();
    test_find();
    test_ctrl_enter();
    test_paint();
    test_language();
    test_bracket_skip();
    test_rescan();
    test_toggle_comment();
    test_highlight_paint();
    test_fold();
    test_fold_md_c();
    test_options();
    test_vi_basic();
    test_vi_no_command_callback();
    test_vi_off_in_handler();
    test_vi_clipboard();
    test_vi_esc_and_visual();
    test_vi_paint_mouse();
    test_vi_readme();
    puts("test_ui_code: ok");
    return 0;
}
