// calc: the calculator window (task 9.4c-b), in two modes, Standard and
// Programmer, switched from the View menu. The logic is in the engines
// (calc_std, calc_prog: host-tested); this file maps buttons and keys to key
// codes and shows what the engines say. Needs the window manager.
//
//   calc [-p]        -p starts in Programmer mode
//
// A window can't change its widgets, so a mode switch opens the other mode's
// window and closes this one; each engine keeps its state in the program.
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "calc_keys.h"
#include "calc_prog.h"
#include "calc_std.h"
#include "ui.h"

#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_BACKSPACE 0x2A
#define HID_DELETE 0x4C
#define HID_KP_ENTER 0x58

#define MARGIN 8
#define GAP 4
// The key sizes (16.35: smaller than the first 48x30 and 44x36).
#define STD_CW 38
#define STD_CH 24
#define PROG_CW 36
#define PROG_ROWS 6
#define MAX_BUTTONS 40
#define BASE_LINES 5          // HEX, DEC, OCT and BIN on two lines
#define GROUPS_H (88 + 54 + 88 + 2 * GAP)   // Width, Sign and Base groups and the gaps
#define BIN_HALF 39           // 8 groups of 4 and 7 spaces: 32 bits

// One button: label, key code, and its place in the grid (cell units).
typedef struct {
    const char *label;
    int key;
    int row, col, rows, cols;
} button_def;

static const button_def STD_BUTTONS[] = {
    { "CE", CK_CLEAR_ENTRY, 0, 0, 1, 1 }, { "C", CK_CLEAR, 0, 1, 1, 1 },
    { "<-", CK_BACK, 0, 2, 1, 1 },        { "/", CK_DIV, 0, 3, 1, 1 },
    { "%", CK_PCT, 1, 0, 1, 1 },          { "sqrt", CK_SQRT, 1, 1, 1, 1 },
    { "1/x", CK_RECIP, 1, 2, 1, 1 },      { "*", CK_MUL, 1, 3, 1, 1 },
    { "7", CK_7, 2, 0, 1, 1 },            { "8", CK_8, 2, 1, 1, 1 },
    { "9", CK_9, 2, 2, 1, 1 },            { "-", CK_SUB, 2, 3, 1, 1 },
    { "4", CK_4, 3, 0, 1, 1 },            { "5", CK_5, 3, 1, 1, 1 },
    { "6", CK_6, 3, 2, 1, 1 },            { "+", CK_ADD, 3, 3, 1, 1 },
    { "1", CK_1, 4, 0, 1, 1 },            { "2", CK_2, 4, 1, 1, 1 },
    { "3", CK_3, 4, 2, 1, 1 },            { "=", CK_EQ, 4, 3, 2, 1 },
    { "+/-", CK_NEG, 5, 0, 1, 1 },        { "0", CK_0, 5, 1, 1, 1 },
    { ".", CK_DOT, 5, 2, 1, 1 },
};

static const button_def PROG_BUTTONS[] = {
    { "A", CK_A, 0, 0, 1, 1 },  { "<<", CK_SHL, 0, 1, 1, 1 }, { ">>", CK_SHR, 0, 2, 1, 1 },
    { "CE", CK_CLEAR_ENTRY, 0, 3, 1, 1 }, { "CLR", CK_CLEAR, 0, 4, 1, 1 },
    { "<-", CK_BACK, 0, 5, 1, 1 },
    { "B", CK_B, 1, 0, 1, 1 },  { "(", CK_LPAREN, 1, 1, 1, 1 }, { ")", CK_RPAREN, 1, 2, 1, 1 },
    { "MOD", CK_PCT, 1, 3, 1, 1 }, { "/", CK_DIV, 1, 4, 1, 1 }, { "NOT", CK_NOT, 1, 5, 1, 1 },
    { "C", CK_C, 2, 0, 1, 1 },  { "7", CK_7, 2, 1, 1, 1 }, { "8", CK_8, 2, 2, 1, 1 },
    { "9", CK_9, 2, 3, 1, 1 },  { "*", CK_MUL, 2, 4, 1, 1 }, { "AND", CK_AND, 2, 5, 1, 1 },
    { "D", CK_D, 3, 0, 1, 1 },  { "4", CK_4, 3, 1, 1, 1 }, { "5", CK_5, 3, 2, 1, 1 },
    { "6", CK_6, 3, 3, 1, 1 },  { "-", CK_SUB, 3, 4, 1, 1 }, { "OR", CK_OR, 3, 5, 1, 1 },
    { "E", CK_E, 4, 0, 1, 1 },  { "1", CK_1, 4, 1, 1, 1 }, { "2", CK_2, 4, 2, 1, 1 },
    { "3", CK_3, 4, 3, 1, 1 },  { "+", CK_ADD, 4, 4, 1, 1 }, { "XOR", CK_XOR, 4, 5, 1, 1 },
    { "F", CK_F, 5, 0, 1, 1 },  { "+/-", CK_NEG, 5, 1, 1, 1 }, { "0", CK_0, 5, 2, 1, 1 },
    { "=", CK_EQ, 5, 3, 1, 3 },
};

enum { MENU_STANDARD = 1, MENU_PROGRAMMER };
enum { RADIO_WIDTH = 1, RADIO_SIGN, RADIO_BASE };    // the kind in a radio's user value

static struct {
    calc_std std;
    calc_prog prog;
    bool programmer;
    ui_window *win;
    ui_widget *display, *expr;
    ui_widget *bases[BASE_LINES];
    ui_widget *buttons[MAX_BUTTONS];
    int button_keys[MAX_BUTTONS];
    int nbuttons;
} app;

// ---- Showing the engines' state ---------------------------------------------------

static void set_text(ui_widget *w, const char *text)
{
    const char *old = ui_widget_text(w);
    if (old == NULL || strcmp(old, text) != 0)
        ui_widget_set_text(w, text);
}

static void show_bases(void)
{
    char line[128], text[96];
    calc_prog_text(&app.prog, 16, text, sizeof text);
    snprintf(line, sizeof line, "HEX  %s", text);
    set_text(app.bases[0], line);
    calc_prog_text(&app.prog, 10, text, sizeof text);
    snprintf(line, sizeof line, "DEC  %s", text);
    set_text(app.bases[1], line);
    calc_prog_text(&app.prog, 8, text, sizeof text);
    snprintf(line, sizeof line, "OCT  %s", text);
    set_text(app.bases[2], line);
    calc_prog_text(&app.prog, 2, text, sizeof text);
    size_t len = strlen(text);
    if (len > BIN_HALF) {       // 64 bits: two lines of 32 (the space at len - 40 is the cut)
        text[len - BIN_HALF - 1] = '\0';
        snprintf(line, sizeof line, "BIN  %s", text);
        set_text(app.bases[3], line);
        snprintf(line, sizeof line, "     %s", text + len - BIN_HALF);
        set_text(app.bases[4], line);
    } else {
        snprintf(line, sizeof line, "BIN  %s", text);
        set_text(app.bases[3], line);
        set_text(app.bases[4], "");
    }
}

static void refresh(void)
{
    if (!app.programmer) {
        set_text(app.display, calc_std_display(&app.std));
        return;
    }
    set_text(app.display, calc_prog_display(&app.prog));
    set_text(app.expr, calc_prog_expr(&app.prog));
    show_bases();
    for (int i = 0; i < app.nbuttons; i++)
        ui_widget_enable(app.buttons[i], calc_prog_key_enabled(&app.prog, app.button_keys[i]));
}

static void press(int key)
{
    if (app.programmer)
        calc_prog_key(&app.prog, key);
    else
        calc_std_key(&app.std, key);
    refresh();
}

// ---- Keyboard ---------------------------------------------------------------------

// The key code for a typed key, 0 when it is none of the calculator's.
static int key_code(const ui_key *k, bool programmer)
{
    if (k->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SUPER))
        return 0;
    switch (k->hid) {
    case HID_ENTER: case HID_KP_ENTER: return CK_EQ;
    case HID_ESC: return CK_CLEAR;
    case HID_BACKSPACE: return CK_BACK;
    case HID_DELETE: return CK_CLEAR_ENTRY;
    }
    if (k->ch == 0 || k->ch > 127)
        return 0;
    int ch = (int)k->ch;
    if (ch == ',')
        return programmer ? 0 : CK_DOT;
    const char *common = "0123456789+-*/=%";
    if (strchr(common, ch) != NULL)
        return ch;
    if (programmer) {
        if (strchr("ABCDEF()&|^~<>", ch) != NULL)
            return ch;
        if (ch >= 'a' && ch <= 'f')
            return toupper(ch);
        return 0;
    }
    return ch == '.' ? CK_DOT : 0;
}

// The widget under all others: it takes the keyboard (the buttons never do, so
// Enter means "=" and not "press the focused button") and paints the face.
static int keys_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        int width, height;
        ui_widget_rect(w, NULL, NULL, &width, &height);
        ui_draw_rect(w, 0, 0, width, height, ui_color(UI_COLOR_FACE), true);
        return 1;
    }
    if (msg == UI_MSG_KEY_DOWN) {
        int key = key_code(arg, app.programmer);
        if (key != 0) {
            press(key);
            return 1;
        }
        return 0;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- Widgets ----------------------------------------------------------------------

// The display: a sunken box with the text at the right, in the field colors.
static int display_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        int width, height;
        ui_widget_rect(w, NULL, NULL, &width, &height);
        ui_draw_rect(w, 0, 0, width, height, ui_color(UI_COLOR_FIELD), true);
        ui_draw_bevel(w, 0, 0, width, height, true);
        const char *text = ui_widget_text(w);
        int x = width - 6 - ui_text_width(w, text);
        ui_draw_text(w, x, (height - ui_font_height(w)) / 2, text, ui_color(UI_COLOR_FIELD_TEXT), -1);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    press((int)(intptr_t)user);
}

// Rows share grid_h evenly (the remainder spreads over the rows), so a grid can end exactly
// where its neighbour does.
static void add_buttons(ui_widget *parent, const button_def *defs, int n, int x0, int y0,
                        int cw, int nrows, int grid_h)
{
    for (int i = 0; i < n && app.nbuttons < MAX_BUTTONS; i++) {
        const button_def *d = &defs[i];
        int x = x0 + d->col * (cw + GAP);
        int top = y0 + d->row * (grid_h + GAP) / nrows;
        int bottom = y0 + (d->row + d->rows) * (grid_h + GAP) / nrows - GAP;
        int y = top;
        int w = d->cols * cw + (d->cols - 1) * GAP;
        int h = bottom - top;
        ui_widget *b = ui_button_new(parent, x, y, w, h, d->label);
        if (b == NULL)
            continue;
        ui_widget_set_flags(b, 0);          // not focusable: the keys widget keeps the keyboard
        ui_on(b, UI_CLICKED, on_click, (void *)(intptr_t)d->key);
        app.buttons[app.nbuttons] = b;
        app.button_keys[app.nbuttons++] = d->key;
    }
}

static void on_radio(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    int kind = (int)((intptr_t)user >> 8), value = (int)((intptr_t)user & 0xFF);
    switch (kind) {
    case RADIO_WIDTH: calc_prog_set_bits(&app.prog, value); break;
    case RADIO_SIGN: calc_prog_set_signed(&app.prog, value != 0); break;
    case RADIO_BASE: calc_prog_set_base(&app.prog, value); break;
    }
    refresh();
}

static void add_radio(ui_widget *group, int index, const char *text, int kind, int value,
                      bool selected)
{
    ui_widget *r = ui_radio_new(group, 6, 16 + index * 17, 0, 0, text);
    if (r == NULL)
        return;
    ui_on(r, UI_CHANGED, on_radio, (void *)(intptr_t)(kind << 8 | value));
    if (selected)
        ui_radio_set(r);
}

static void add_radio_groups(ui_widget *parent, int x, int y)
{
    static const int widths[] = { 8, 16, 32, 64 };
    static const struct { const char *text; int base; } bases[] = {
        { "HEX", 16 }, { "DEC", 10 }, { "OCT", 8 }, { "BIN", 2 } };
    char text[8];
    ui_widget *g = ui_group_new(parent, x, y, 92, 88, "Width");
    for (int i = 0; g != NULL && i < 4; i++) {
        snprintf(text, sizeof text, "%d", widths[i]);
        add_radio(g, i, text, RADIO_WIDTH, widths[i], app.prog.bits == widths[i]);
    }
    y += 88 + 4;
    g = ui_group_new(parent, x, y, 92, 54, "Sign");
    if (g != NULL) {
        add_radio(g, 0, "Signed", RADIO_SIGN, 1, app.prog.is_signed);
        add_radio(g, 1, "Unsigned", RADIO_SIGN, 0, !app.prog.is_signed);
    }
    y += 54 + 4;
    g = ui_group_new(parent, x, y, 92, 88, "Base");
    for (int i = 0; g != NULL && i < 4; i++)
        add_radio(g, i, bases[i].text, RADIO_BASE, bases[i].base, app.prog.base == bases[i].base);
}

static void build_standard(ui_widget *root)
{
    const int cw = STD_CW, ch = STD_CH;
    int width = 4 * cw + 3 * GAP;
    app.display = ui_widget_new(root, display_proc, MARGIN, MARGIN, width, 28, 0);
    if (app.display != NULL)
        ui_widget_set_font(app.display, 2);
    add_buttons(root, STD_BUTTONS, sizeof STD_BUTTONS / sizeof STD_BUTTONS[0], MARGIN, 44, cw, 6, 6 * ch + 5 * GAP);
}

static void build_programmer(ui_widget *root)
{
    const int cw = PROG_CW, left = MARGIN + 92 + MARGIN;
    int width = left - MARGIN + 6 * cw + 5 * GAP;
    app.expr = ui_label_new(root, MARGIN, 4, width, 11, "");
    if (app.expr != NULL) {
        ui_widget_set_font(app.expr, 4);
        ui_label_set_align(app.expr, UI_ALIGN_RIGHT);
    }
    app.display = ui_widget_new(root, display_proc, MARGIN, 17, width, 26, 0);
    if (app.display != NULL)
        ui_widget_set_font(app.display, 2);
    for (int i = 0; i < BASE_LINES; i++)
        app.bases[i] = ui_label_new(root, MARGIN, 48 + i * 14, width, 14, "");
    add_radio_groups(root, MARGIN, 124);
    add_buttons(root, PROG_BUTTONS, sizeof PROG_BUTTONS / sizeof PROG_BUTTONS[0], left, 124, cw, PROG_ROWS, GROUPS_H);
}

// ---- Windows ----------------------------------------------------------------------

static void open_window(void);

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    int id = *(int *)arg;
    bool programmer = id == MENU_PROGRAMMER;
    if ((id != MENU_STANDARD && id != MENU_PROGRAMMER) || programmer == app.programmer)
        return;
    ui_window *old = app.win;
    app.programmer = programmer;
    open_window();
    if (app.win != old)
        ui_widget_destroy(old);
    else
        app.programmer = !programmer;       // the new window failed: stay as we were
}

static void set_menu(ui_window *win)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "View" },
        { 1, app.programmer ? 0 : WM_MENU_CHECKED, MENU_STANDARD, 0, 0, "Standard" },
        { 1, app.programmer ? WM_MENU_CHECKED : 0, MENU_PROGRAMMER, 0, 0, "Programmer" },
    };
    ui_window_set_menu(win, items, sizeof items / sizeof items[0]);
    ui_on(win, UI_MENU, on_menu, NULL);
}

// A window for the current mode; app.win stays as it was when it fails.
static void open_window(void)
{
    int w = app.programmer ? 6 * PROG_CW + 5 * GAP + 92 + 3 * MARGIN
                           : 4 * STD_CW + 3 * GAP + 2 * MARGIN;
    int h = app.programmer ? 124 + GROUPS_H + MARGIN   // the three radio groups are taller than the keys
                           : 44 + 6 * STD_CH + 5 * GAP + MARGIN;
    ui_window *win = ui_window_new("Calculator", w, h, 0);
    if (win == NULL) {
        fprintf(stderr, "calc: can't open the window: %s\n", strerror(errno));
        return;
    }
    app.win = win;
    app.nbuttons = 0;
    ui_widget *keys = ui_widget_new(win, keys_proc, 0, 0, w, h, 0);
    if (keys == NULL) {
        fprintf(stderr, "calc: can't create the keyboard widget: %s\n", strerror(errno));
        return;
    }
    ui_widget_set_flags(keys, UI_FOCUSABLE);
    if (app.programmer)
        build_programmer(keys);
    else
        build_standard(keys);
    set_menu(win);
    ui_widget_focus(keys);
    refresh();
}

int main(int argc, char **argv)
{
    calc_std_init(&app.std);
    calc_prog_init(&app.prog);
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "-p") != 0)) {
        fprintf(stderr, "usage: calc [-p]\n");
        return 2;
    }
    app.programmer = argc == 2;
    if (ui_init() < 0) {
        fprintf(stderr, "calc: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    open_window();
    int status = 1;
    if (app.win != NULL)
        status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
