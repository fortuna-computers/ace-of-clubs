#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_A 0x04
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_CHAR 0x10   // any key with a character


static void start(void)
{
    fake_reset();
    assert(ui_init() == 0);
}

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        assert(saved >= 0 && null >= 0);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

#define HID_C 0x06

#define HX 10   // the view's corner in the window
#define HY 10
#define HW 600
#define HH 118   // 8 rows of 14 px + 6

#define CTRL UI_MOD_CTRL
#define SHIFT UI_MOD_SHIFT

static int cursors;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_HEX_CURSOR)
        cursors++;
}

static void with_keyboard(void)
{
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
}

static void key(int hid, unsigned mods)
{
    fake_key(1, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, mods, false);
    assert(ui_dispatch() == 0);
}

// Pointer position of cell column c, row r (the middle of the cell).
static int px(int c) { return HX + 3 + c * 7 + 3; }
static int py(int r) { return HY + 3 + r * 14 + 7; }

static void press(int x, int y, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, x, y, true, mods);
    assert(ui_dispatch() == 0);
}

static void release(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void move(int x, int y)
{
    fake_move(1, x, y, 1);
    assert(ui_dispatch() == 0);
}

static void wheel(int x, int y, int dir)
{
    fake_press(1, dir > 0 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN, x, y, true);
    assert(ui_dispatch() == 0);
}

static void sel_is(ui_widget *w, size_t a, size_t b)
{
    size_t s, e;
    assert(ui_hex_selection(w, &s, &e) == 0);
    if (s != a || e != b)
        fprintf(stderr, "selection %zu..%zu, want %zu..%zu\n", s, e, a, b);
    assert(s == a && e == b);
}

static void clip_is(const char *t)
{
    if (strcmp(fake_clip(), t) != 0)
        fprintf(stderr, "clipboard \"%s\", want \"%s\"\n", fake_clip(), t);
    assert(strcmp(fake_clip(), t) == 0);
}

// n bytes 0, 1, 2... in a view at (HX, HY), focused, keyboard on.
static ui_widget *setup(ui_window **win, size_t n)
{
    start();
    *win = ui_window_new("H", 700, 300, 0);
    ui_widget *h = ui_hex_new(*win, HX, HY, HW, HH);
    assert(h != NULL && ui_on(h, UI_HEX_CURSOR, on_event, NULL) == 0);
    uint8_t *b = malloc(n + 1);
    for (size_t i = 0; i < n; i++)
        b[i] = (uint8_t)i;
    assert(ui_hex_set_data(h, b, n) == 0);
    free(b);
    with_keyboard();
    assert(ui_widget_focus(h) == 0);
    cursors = 0;
    return h;
}

static void test_row_text(void)
{
    char out[80];
    uint8_t b[16];
    for (int i = 0; i < 16; i++)
        b[i] = (uint8_t)(0x40 + i);
    ui__hex_row_text(out, b, 16, 0x10);
    assert(strcmp(out, "00000010:  40 41 42 43 44 45 46 47  48 49 4A 4B 4C 4D 4E 4F "
                       "|@ABCDEFGHIJKLMNO|") == 0);
    assert(strlen(out) == 78 && out[60] == '|' && out[77] == '|');
    ui__hex_row_text(out, b, 16, 0x13);
    assert(strncmp(out, "00000013:", 9) == 0);
    ui__hex_row_text(out, b, 16, 0x23);
    assert(strncmp(out, "00000023:", 9) == 0);
    uint8_t s[3] = { 'A', 'B', 'C' };
    ui__hex_row_text(out, s, 3, 0);
    assert(strncmp(out, "00000000:  41 42 43 ", 20) == 0);
    assert(out[60] == '|' && strncmp(out + 61, "ABC ", 4) == 0 && out[77] == '|');
    uint8_t odd[7] = { 0x00, 0x1F, 0x7F, 0x80, 0xFF, 0x20, 0x7E };
    ui__hex_row_text(out, odd, 7, 0);
    assert(strncmp(out + 61, ".....", 5) == 0 && out[66] == ' ' && out[67] == '~');
}

static void test_hit(void)
{
    int pane;
    assert(ui__hex_hit(0, &pane) == 0 && pane == -1);
    assert(ui__hex_hit(10, &pane) == 0 && pane == -1);
    assert(ui__hex_hit(11, &pane) == 0 && pane == 0);
    assert(ui__hex_hit(12, &pane) == 0 && pane == 0);
    assert(ui__hex_hit(13, &pane) == 0 && pane == 0);   // the gap goes to the byte before
    assert(ui__hex_hit(14, &pane) == 1 && pane == 0);
    assert(ui__hex_hit(32, &pane) == 7 && pane == 0);
    assert(ui__hex_hit(35, &pane) == 7 && pane == 0);   // the group gap
    assert(ui__hex_hit(36, &pane) == 8 && pane == 0);
    assert(ui__hex_hit(57, &pane) == 15 && pane == 0);
    assert(ui__hex_hit(59, &pane) == 15 && pane == 0);
    assert(ui__hex_hit(60, &pane) == 0 && pane == 1);
    assert(ui__hex_hit(61, &pane) == 0 && pane == 1);
    assert(ui__hex_hit(68, &pane) == 7 && pane == 1);
    assert(ui__hex_hit(69, &pane) == 8 && pane == 1);
    assert(ui__hex_hit(76, &pane) == 15 && pane == 1);
    assert(ui__hex_hit(77, &pane) == 16 && pane == 1);
    assert(ui__hex_hit(90, &pane) == 16 && pane == 1);
}

static void test_data(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 40);
    size_t n;
    const uint8_t *d = ui_hex_data(h, &n);
    assert(n == 40 && d[39] == 39);
    assert(ui_hex_set_data(h, NULL, 0) == 0);
    d = ui_hex_data(h, &n);
    assert(d != NULL && n == 0);
    sel_is(h, 0, 0);
    // The limit.
    uint8_t b[10] = { 1, 2, 3 };
    assert(ui_hex_set_data(h, b, 10) == 0);
    // The base: only the offset column's number moves (the row text is checked in test_row_text).
    assert(ui_hex_select(h, 2, 4) == 0);
    assert(ui_hex_set_base(h, 0x13) == 0);
    sel_is(h, 2, 4);
    assert(ui_hex_set_data(h, b, 10) == 0);   // keeps the base and the selection's 0-based positions
    assert(ui_hex_set_base(h, 0) == 0);
    quiet(true);
    assert(ui_hex_set_max_length(h, 5) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_hex_set_max_length(h, 10) == 0);
    quiet(true);
    assert(ui_hex_set_data(h, b, 11) == -1 && errno == EFBIG);
    quiet(false);
    d = ui_hex_data(h, &n);
    assert(n == 10 && d[2] == 3);   // unchanged
    // Another kind of widget.
    ui_widget *l = ui_label_new(win, 0, 0, 0, 0, "x");
    quiet(true);
    assert(ui_hex_set_base(l, 1) == -1 && errno == EINVAL);
    quiet(false);
    quiet(true);
    assert(ui_hex_set_data(l, b, 1) == -1 && errno == EINVAL);
    assert(ui_hex_data(l, &n) == NULL && errno == EINVAL);
    assert(ui_hex_select(l, 0, 1) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_keys(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 40);
    key(HID_RIGHT, 0);
    sel_is(h, 1, 1);
    assert(cursors == 1);
    key(HID_LEFT, 0);
    key(HID_LEFT, 0);
    sel_is(h, 0, 0);
    key(HID_END, CTRL);
    sel_is(h, 40, 40);
    key(HID_RIGHT, 0);
    sel_is(h, 40, 40);
    key(HID_UP, 0);
    sel_is(h, 24, 24);
    key(HID_UP, 0);
    key(HID_UP, 0);
    sel_is(h, 8, 8);
    key(HID_UP, 0);
    sel_is(h, 8, 8);   // row 0 stays
    key(HID_DOWN, 0);
    key(HID_DOWN, 0);
    sel_is(h, 40, 40);   // 8 + 32 = 40 = length
    key(HID_HOME, CTRL);
    key(HID_DOWN, 0);
    key(HID_DOWN, 0);
    key(HID_DOWN, 0);
    sel_is(h, 40, 40);   // down from row 2 goes to the length
    key(HID_HOME, CTRL);
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);
    key(HID_END, 0);
    sel_is(h, 15, 15);
    key(HID_HOME, 0);
    sel_is(h, 0, 0);
    key(HID_RIGHT, SHIFT);
    key(HID_RIGHT, SHIFT);
    key(HID_RIGHT, SHIFT);
    sel_is(h, 0, 3);
    key(HID_A, CTRL);
    sel_is(h, 0, 40);
    // Tab switches the pane and emits.
    int c = cursors;
    key(HID_TAB, 0);
    assert(cursors == c + 1);
    // Ctrl+Tab leaves.
    ui_widget *other = ui_button_new(win, 10, 150, 0, 0, "ok");
    (void)other;
    key(HID_TAB, CTRL);
    assert(!ui_widget_has_focus(h));
    ui_exit();
}

static void test_paging_and_scroll(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 1000);   // 63 rows with the end position
    ui_widget *bar = h->first;
    assert(ui_widget_visible(bar));
    key(HID_PAGEDOWN, 0);
    sel_is(h, 7 * 16, 7 * 16);   // a page is 7 rows (8 visible - 1)
    assert(ui_scroll_value(bar) == 7);
    key(HID_PAGEUP, 0);
    sel_is(h, 0, 0);
    assert(ui_scroll_value(bar) == 0);
    key(HID_END, CTRL);
    sel_is(h, 1000, 1000);
    assert(ui_scroll_value(bar) == 63 - 8);
    wheel(px(20), py(2), 1);
    assert(ui_scroll_value(bar) == 63 - 8 - 3);
    ui_exit();
}

static void test_bar_visibility(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 127);   // 8 rows
    assert(!ui_widget_visible(h->first));
    assert(ui_hex_set_data(h, (uint8_t[128]){ 0 }, 128) == 0);   // the end position: row 9
    assert(ui_widget_visible(h->first));
    assert(ui_hex_set_data(h, (uint8_t[129]){ 0 }, 129) == 0);
    assert(ui_widget_visible(h->first));
    ui_exit();
}

static void test_mouse(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 100);
    // Click on the ASCII byte 5 of row 2.
    press(px(61 + 5), py(2), 0);
    release(px(61 + 5), py(2));
    sel_is(h, 37, 37);
    assert(cursors == 1);
    // Hex pane, byte 3 of row 1 (cells 20-21).
    press(px(20), py(1), 0);
    release(px(20), py(1));
    sel_is(h, 19, 19);
    // Drag from byte 2 to byte 5 (row 0, hex pane).
    press(px(17), py(0), 0);
    move(px(26), py(0));
    release(px(26), py(0));
    sel_is(h, 2, 6);
    // Backwards: from byte 5 to byte 2 selects the same bytes.
    press(px(26), py(0), 0);
    move(px(17), py(0));
    release(px(17), py(0));
    sel_is(h, 6, 2);
    // Past the end of the data: the length.
    press(px(61 + 3), py(7), 0);
    release(px(61 + 3), py(7));
    sel_is(h, 100, 100);
    // Shift+click extends.
    press(px(11), py(0), 0);
    release(px(11), py(0));
    press(px(26), py(0), SHIFT);
    release(px(26), py(0));
    sel_is(h, 0, 5);
    // The wheel scrolls (100 bytes: 7 rows, all fit; scroll after growing).
    ui_exit();
}

static void test_wheel(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 400);
    fake_clear();
    wheel(px(20), py(2), -1);
    assert(ui_scroll_value(h->first) == 3);
    assert(fake_count("scroll 0,") == 1);   // 16.28e
    wheel(px(20), py(2), 1);
    assert(ui_scroll_value(h->first) == 0);
    ui_exit();
}

static void test_copy(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 100);
    // No selection: nothing, clipboard untouched.
    fake_clip_put(1, "keep");
    assert(ui_widget_edit(h, UI_EDIT_COPY) == 0);
    clip_is("keep");
    assert(ui_hex_select(h, 2, 5) == 0);
    assert(ui_widget_edit(h, UI_EDIT_COPY) == 1);
    clip_is("02 03 04");
    // ASCII pane: bytes 0x41 0x42 and a control.
    uint8_t b[4] = { 0x01, 0x41, 0x42, 0x7F };
    assert(ui_hex_set_data(h, b, 4) == 0);
    key(HID_TAB, 0);
    assert(ui_hex_select(h, 0, 3) == 0);
    key(HID_C, CTRL);
    clip_is(".AB");
    // Cut does nothing in overwrite mode.
    assert(ui_widget_edit(h, UI_EDIT_CUT) == 0);
    // Select All then Copy of no bytes: 0.
    assert(ui_hex_set_data(h, NULL, 0) == 0);
    assert(ui_widget_edit(h, UI_EDIT_SELECT_ALL) == 1);
    assert(ui_widget_edit(h, UI_EDIT_COPY) == 0);
    ui_exit();
}

static void test_select(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 40);
    assert(ui_hex_select(h, 100, 200) == 0);
    sel_is(h, 40, 40);
    assert(ui_hex_select(h, 7, 3) == 0);
    sel_is(h, 7, 3);
    assert(ui_hex_selection(h, NULL, NULL) == 0);
    assert(cursors == 0);   // the program's calls never emit
    ui_exit();
}

static void test_paint(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 20);
    fake_clear();
    ui_widget_invalidate(h);
    assert(ui_dispatch() == 0);
    assert(fake_count("\"00000010:\"") == 1);
    assert(fake_count("\" 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F |") == 1);   // after the cursor's cell
    ui_exit();
}

// 16.47: a move of the selection repaints only the rows that changed, with no blank frame.
static void test_less_repaint(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 200);
    ui_widget_invalidate(h);
    assert(ui_dispatch() == 0);
    press(px(11), py(0), 0);
    move(px(14), py(0));
    assert(cursors == 2);
    fake_clear();
    move(px(17), py(0));                      // another byte, same row
    assert(fake_count("clip ") == 1);
    assert(cursors == 3);
    fake_clear();
    move(px(18), py(0));                      // same byte (the ASCII cell is not the hex one)
    move(px(19), py(0));
    int c = cursors;
    fake_clear();
    move(px(19), py(0));                      // nothing changed
    assert(fake_count("clip ") == 0 && cursors == c);
    fake_clear();
    move(px(19), py(2));                      // down to row 2: rows 0 (more selected), 1 and 2
    assert(fake_count("clip ") == 1 && fake_count("clip 12,13 580x42") == 1);   // merged
    fake_clear();
    move(px(19), py(8));                      // below the view: scrolls by pixels
    assert(fake_count("scroll 0,") == 1);
    assert(fake_count("clip 2,2 ") == 0);
    release(px(19), py(8));
    ui_exit();
}

static void test_keys_repaint(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 200);
    ui_widget_invalidate(h);
    assert(ui_dispatch() == 0);
    fake_clear();
    key(HID_RIGHT, SHIFT);                    // the cursor and the selection stay on row 0
    assert(fake_count("clip ") == 1);
    ui_hex_select(h, 10, 10);
    assert(ui_dispatch() == 0);
    fake_clear();
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);
    key(HID_RIGHT, 0);                        // 10 -> 16: leaves row 0 for row 1
    assert(fake_count("clip ") >= 2);
    ui_exit();
}

// 16.47: no fill of the whole view before the text.
static void test_no_blank_frame(void)
{
    ui_window *win;
    ui_widget *h = setup(&win, 20);
    fake_clear();
    ui_widget_invalidate(h);
    assert(ui_dispatch() == 0);
    assert(fake_count("rect 0,0 600x118") == 0);
    assert(fake_count("rect 2,2 ") == 0 || fake_count("rect 2,2 596x118") == 0);
    ui_exit();
}

// ---- Editing (9.16a2) ----

static int changes;

static void on_change(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    changes++;
}

static void typech(int c)
{
    fake_key(1, HID_CHAR, (uint32_t)c, 0, true);
    assert(ui_dispatch() == 0);
    fake_key(1, HID_CHAR, (uint32_t)c, 0, false);
    assert(ui_dispatch() == 0);
}

static void typestr(const char *t)
{
    for (; *t; t++)
        typech(*t);
}

static ui_widget *esetup(ui_window **win, const uint8_t *b, size_t n)
{
    ui_widget *h = setup(win, 0);
    assert(ui_hex_set_data(h, b, n) == 0);
    assert(ui_on(h, UI_CHANGED, on_change, NULL) == 0);
    changes = 0;
    return h;
}

static void data_is(ui_widget *h, const char *hex)
{
    size_t n;
    const uint8_t *d = ui_hex_data(h, &n);
    char got[200] = "";
    for (size_t i = 0; i < n; i++)
        sprintf(got + strlen(got), "%s%02X", i ? " " : "", d[i]);
    if (strcmp(got, hex) != 0)
        fprintf(stderr, "data \"%s\", want \"%s\"\n", got, hex);
    assert(strcmp(got, hex) == 0);
}

static void test_type_hex(void)
{
    ui_window *win;
    uint8_t z[2] = { 0, 0 };
    ui_widget *h = esetup(&win, z, 2);
    typech('4');
    data_is(h, "40 00");
    sel_is(h, 0, 0);
    typech('1');
    data_is(h, "41 00");
    sel_is(h, 1, 1);
    assert(changes == 2);
    typech('g');            // ignored
    typech(' ');
    assert(changes == 2);
    // One digit then Right keeps the high nibble and clears low.
    typech('f');
    key(HID_LEFT, 0);
    key(HID_RIGHT, 0);
    typech('2');
    typech('3');
    data_is(h, "41 23");
    // Typing at the end appends.
    sel_is(h, 2, 2);
    typech('A');
    typech('b');
    data_is(h, "41 23 AB");
    // One undo step for the second run, '23' and the appended 'AB'.
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "41 F0");   // back to after the lone digit
    ui_exit();
}

static void test_type_insert(void)
{
    ui_window *win;
    uint8_t z[2] = { 0, 0 };
    ui_widget *h = esetup(&win, z, 2);
    assert(ui_hex_set_insert(h, true) == 0 && ui_hex_insert(h));
    key(HID_RIGHT, 0);
    typech('4');
    data_is(h, "00 40 00");
    typech('1');
    data_is(h, "00 41 00");
    sel_is(h, 2, 2);
    // A selection is replaced by the new byte.
    assert(ui_hex_select(h, 0, 3) == 0);
    typech('7');
    data_is(h, "70");
    typech('7');
    data_is(h, "77");
    // The Ins key toggles and emits.
    cursors = 0;
    key(0x49, 0);
    assert(!ui_hex_insert(h) && cursors == 1);
    key(0x49, 0);
    assert(ui_hex_insert(h) && cursors == 2);
    ui_exit();
}

static void test_type_ascii(void)
{
    ui_window *win;
    uint8_t z[3] = { 0, 0, 0 };
    ui_widget *h = esetup(&win, z, 3);
    key(HID_TAB, 0);
    typech('A');
    data_is(h, "41 00 00");
    sel_is(h, 1, 1);
    fake_key(1, HID_CHAR, 0x01, 0, true);   // a control character: ignored
    assert(ui_dispatch() == 0);
    assert(changes == 1);
    assert(ui_hex_set_insert(h, true) == 0);
    typech('b');
    data_is(h, "41 62 00 00");
    ui_exit();
}

static void test_delete(void)
{
    ui_window *win;
    uint8_t b[4] = { 1, 2, 3, 4 };
    ui_widget *h = esetup(&win, b, 4);
    // Overwrite: Backspace moves, Delete does nothing.
    key(HID_RIGHT, 0);
    key(HID_BACKSPACE, 0);
    sel_is(h, 0, 0);
    key(HID_DELETE, 0);
    data_is(h, "01 02 03 04");
    assert(changes == 0);
    typech('f');
    key(HID_BACKSPACE, 0);   // low set: back to the high nibble, byte kept
    sel_is(h, 0, 0);
    // Insert.
    assert(ui_hex_set_insert(h, true) == 0);
    key(HID_DELETE, 0);
    data_is(h, "02 03 04");
    key(HID_RIGHT, 0);
    key(HID_BACKSPACE, 0);
    data_is(h, "03 04");
    key(HID_END, CTRL);
    key(HID_DELETE, 0);     // at the length: nothing
    data_is(h, "03 04");
    assert(ui_hex_select(h, 0, 2) == 0);
    key(HID_BACKSPACE, 0);
    data_is(h, "");
    ui_exit();
}

static void test_cut_paste(void)
{
    ui_window *win;
    uint8_t b[4] = { 0, 1, 2, 3 };
    ui_widget *h = esetup(&win, b, 4);
    assert(ui_hex_select(h, 0, 2) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_CUT) == 0);
    assert(ui_widget_edit(h, UI_EDIT_CUT) == 0);
    assert(ui_hex_set_insert(h, true) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_CUT) == 1);
    assert(ui_widget_edit(h, UI_EDIT_CUT) == 1);
    clip_is("00 01");
    data_is(h, "02 03");
    assert(changes == 1);
    // Paste hex.
    assert(ui_clip_set_text("de AD\nbe ef", 11) == 0);
    sel_is(h, 0, 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    data_is(h, "DE AD BE EF 02 03");
    sel_is(h, 4, 4);
    // Refused clipboards change nothing.
    const char *bad[] = { "DEA", "DE XX", "" };
    for (int i = 0; i < 3; i++) {
        assert(ui_clip_set_text(bad[i], strlen(bad[i])) == 0);
        assert(ui_widget_edit(h, UI_EDIT_PASTE) == 0);
    }
    data_is(h, "DE AD BE EF 02 03");
    // Overwrite: from the cursor, cut at the end of the data.
    assert(ui_hex_set_insert(h, false) == 0);
    assert(ui_hex_select(h, 4, 4) == 0);
    assert(ui_clip_set_text("11 22 33 44", 11) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    data_is(h, "DE AD BE EF 11 22");
    sel_is(h, 6, 6);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 0);   // at the end nothing fits
    // Insert past the limit: cut to fit.
    assert(ui_hex_set_insert(h, true) == 0);
    assert(ui_hex_set_max_length(h, 8) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    data_is(h, "DE AD BE EF 11 22 11 22");
    // ASCII pane: the text's bytes.
    key(HID_TAB, 0);
    assert(ui_hex_set_max_length(h, 0) == 0);
    assert(ui_clip_set_text("\xc3\xa9", 2) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    data_is(h, "DE AD BE EF 11 22 11 22 C3 A9");
    ui_exit();
}

// Review 16.10 §5.1: a paste after a half-typed byte that leaves the cursor
// at the end must not keep the low nibble pending (it read and spliced past
// the data).
static void test_paste_ends_half_byte(void)
{
    ui_window *win;
    uint8_t b[4] = { 0, 1, 2, 3 };
    ui_widget *h = esetup(&win, b, 4);
    assert(ui_hex_set_insert(h, false) == 0);
    assert(ui_hex_select(h, 2, 2) == 0);
    typech('a');                     // the high nibble of byte 2
    data_is(h, "00 01 A2 03");
    assert(ui_clip_set_text("11 22", 5) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    data_is(h, "00 01 11 22");
    sel_is(h, 4, 4);
    typech('5');                     // a new byte at the end, not the low nibble
    data_is(h, "00 01 11 22 50");
    typech('6');
    data_is(h, "00 01 11 22 56");
    ui_exit();
}

static void test_undo(void)
{
    ui_window *win;
    uint8_t b[4] = { 0, 0, 0, 0 };
    ui_widget *h = esetup(&win, b, 4);
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 0);
    typestr("112233");               // one step
    data_is(h, "11 22 33 00");
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 1);
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "00 00 00 00");
    sel_is(h, 0, 0);
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_REDO) == 1);
    assert(ui_widget_edit(h, UI_EDIT_REDO) == 1);
    data_is(h, "11 22 33 00");
    // A cursor jump between two typings: two steps.
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    typestr("11");
    key(HID_END, CTRL);
    key(HID_LEFT, 0);
    typestr("99");
    data_is(h, "11 00 00 99");
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "11 00 00 00");
    sel_is(h, 3, 3);
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "00 00 00 00");
    // A new edit clears redo.
    assert(ui_widget_can_edit(h, UI_EDIT_REDO) == 1);
    typech('5');
    assert(ui_widget_can_edit(h, UI_EDIT_REDO) == 0);
    // set_data clears everything.
    assert(ui_hex_set_data(h, b, 4) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 0);
    // Insert-mode typing undoes whole too, with the half byte.
    assert(ui_hex_set_insert(h, true) == 0);
    typestr("abc");
    data_is(h, "AB C0 00 00 00 00");
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "00 00 00 00");
    // Ctrl+Z / Ctrl+Y keys.
    assert(ui_widget_edit(h, UI_EDIT_REDO) == 1);
    key(0x1D, CTRL);   // Z
    data_is(h, "00 00 00 00");
    key(0x1C, CTRL);   // Y
    data_is(h, "AB C0 00 00 00 00");
    ui_exit();
}

static void test_undo_cap(void)
{
    ui_window *win;
    ui_widget *h = esetup(&win, NULL, 0);
    assert(ui_hex_set_insert(h, true) == 0);
    size_t n = 40 * 1024;
    uint8_t *big = calloc(n, 1);
    char *hexs = malloc(n * 3 + 1);
    for (size_t i = 0; i < n; i++)
        memcpy(hexs + 3 * i, "00 ", 3);
    assert(ui_clip_set_text(hexs, n * 3 - 1) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 1);
    size_t len;
    ui_hex_data(h, &len);
    assert(len == n);
    typech('4');
    typech('1');   // the paste's step is over the cap and goes
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    ui_hex_data(h, &len);
    assert(len == n);
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 0);
    free(big);
    free(hexs);
    ui_exit();
}

static void test_readonly_replace(void)
{
    ui_window *win;
    uint8_t b[4] = { 1, 2, 3, 4 };
    ui_widget *h = esetup(&win, b, 4);
    assert(ui_hex_select(h, 0, 2) == 0);
    assert(ui_hex_set_readonly(h, true) == 0);
    typech('f');
    key(HID_DELETE, 0);
    assert(ui_clip_set_text("AA", 2) == 0);
    assert(ui_widget_edit(h, UI_EDIT_PASTE) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_PASTE) == 0);
    assert(ui_widget_edit(h, UI_EDIT_COPY) == 1);
    clip_is("01 02");
    data_is(h, "01 02 03 04");
    assert(changes == 0);
    assert(ui_hex_set_readonly(h, false) == 0);
    // ui_hex_replace: silent, any mode, one undo step, ordered and clamped.
    assert(ui_hex_set_insert(h, true) == 0);
    assert(ui_hex_replace(h, 3, 1, "\xAA", 1) == 0);
    data_is(h, "01 AA 04");
    sel_is(h, 2, 2);
    assert(changes == 0);
    assert(ui_widget_edit(h, UI_EDIT_UNDO) == 1);
    data_is(h, "01 02 03 04");
    assert(ui_hex_replace(h, 99, 100, "\x09", 1) == 0);
    data_is(h, "01 02 03 04 09");
    assert(ui_hex_set_max_length(h, 5) == 0);
    quiet(true);
    assert(ui_hex_replace(h, 0, 0, "\x01", 1) == -1 && errno == EFBIG);
    assert(ui_hex_replace(h, 0, 0, NULL, 1) == -1 && errno == EINVAL);
    quiet(false);
    data_is(h, "01 02 03 04 09");
    ui_exit();
}

static void test_can_edit(void)
{
    ui_window *win;
    uint8_t b[2] = { 1, 2 };
    ui_widget *h = esetup(&win, b, 2);
    assert(ui_widget_can_edit(h, UI_EDIT_COPY) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_PASTE) == 1);
    assert(ui_widget_can_edit(h, UI_EDIT_SELECT_ALL) == 1);
    assert(ui_widget_can_edit(h, UI_EDIT_UNDO) == 0);
    assert(ui_hex_select(h, 0, 1) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_COPY) == 1);
    assert(ui_widget_can_edit(h, UI_EDIT_CUT) == 0);
    assert(ui_hex_set_insert(h, true) == 0);
    assert(ui_widget_can_edit(h, UI_EDIT_CUT) == 1);
    ui_exit();
}

int main(void)
{
    test_row_text();
    test_hit();
    test_data();
    test_keys();
    test_paging_and_scroll();
    test_bar_visibility();
    test_mouse();
    test_wheel();
    test_copy();
    test_select();
    test_paint();
    test_less_repaint();
    test_keys_repaint();
    test_no_blank_frame();
    test_type_hex();
    test_type_insert();
    test_type_ascii();
    test_delete();
    test_cut_paste();
    test_paste_ends_half_byte();
    test_undo();
    test_undo_cap();
    test_readonly_replace();
    test_can_edit();
    puts("test_ui_hex: ok");
    return 0;
}
