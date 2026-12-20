// uidemo: the widget library (sdk/ui) for checks by hand with the real
// In 9.5b, a "Split" window: a left/right split whose right pane holds a top/bottom split, labels stretched on UI_SPLIT_LAYOUT.
// In 9.5a, a "Tabs" window: a tab strip over three pages, a modified and a closable tab, and "Many" adding 12 tabs for the scroll arrows.
// mouse and keyboard; each widget task adds its widget here. In 9.2.17b, a
// "Tree" window: a fake file system whose folders fill lazily when opened
// (UI_EXPAND; "empty" turns into a leaf), a label showing the selection and
// Enter or a double-click printing the node's path. In 9.2.13, the
// clipboard: Ctrl+X/C/V (and Ctrl+Ins, Shift+Del, Shift+Ins) and a
// right-click menu in every field and area, and an Edit menu on the
// "Fields" and "Text areas" windows acting on the focused widget; check
// copying between them, between two programs, and `wm clip` from sh. In 9.2.12a, a
// "Dialogs" window: one button opens a custom dialog (asynchronous: its
// result comes as UI_DIALOG_DONE), another one runs a dialog with
// ui_dialog_run whose own button runs a second one over it; a label shows
// the results; a "Font..." button runs the font dialog (9.2.20) and applies the
// pick to a sample label; "Open file..." and "Save file..." run the file dialog (9.2.21)
// and show the picked path in a message box. Check: clicking the blocked owner raises its dialog, the
// owner's close box does nothing, Alt+Tab and the Windows menu list one
// entry, minimizing and restoring the owner takes the dialog along, and
// the dialog stays put when the owner is dragged. In 9.2.11, a
// "Text areas" window: a notes area (word wrap; Enter inserts a line, Tab a
// tab, Ctrl+Tab moves the focus, Ctrl+Enter prints the text), a no-wrap area
// with a horizontal bar, and a read-only log a timer feeds every second
// (the view follows the end unless scrolled up; capped at 1 KB). In 9.2.10, a
// "Group, image, progress" window: a group box holding a framed image (a
// 16x16 pattern uploaded here and again after kshell) and an empty framed
// one; a "Progress" group with a bar running 0-100 with its percent, a bar
// of -50..50 moved by two buttons, and a busy bar a button turns on and
// off; a group with two radios beside another group's, one choice each. In 9.2.9, a
// "Context menus" window: a right-click (or Shift+F10, the Menu key) on its
// background opens a popup menu (items, a separator, a disabled item, a
// checked one, a submenu; the pick is printed), and a list box has its own
// (a right press selects the row first). In 9.2.8, a
// "Drop-downs" window: five colors (a label shows the pick), 40 items (a
// scrollbar in the list), one at the window's bottom (drag the window low
// on the screen and it opens upward) and a disabled one. In 9.2.7, a "Lists" window: a single list of 30 rows (Enter
// prints the row), a multiple one and a disabled one. In 9.2.6, a
// "Scrollbars" window: horizontal and vertical bars with their value shown, and a disabled one. In 9.2.5, a
// "Fields" window: a name field (Enter prints it), a password field, a field
// limited to 5 bytes and a disabled one. In 9.2.2 and
// 9.2.4, a "Choices" window: check boxes (one disabled), two radio groups
// and a label showing the current choices. In 9.2.2 and
// 9.2.3, a window with a label, buttons (OK is the default one, Cancel the
// cancel one; they print to stdout), a disabled button and one that
// changes its text at each click. In 9.2.1: "counter" boxes (the custom widget of ui.h's example): click one, or
// focus it with Tab / Shift+Tab and press Space; one is disabled, one sits
// half outside a smaller panel to show clipping. Start it under the WM
// (`wm &`, then `/sys/demos/uidemo &`); the close box ends it.
// `uidemo NAME...` opens only the named windows (the table above main).
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ui.h>
#include <ui_font.h>
#include <ui_code.h>
#include <ui_view.h>
#include <wm_client.h>

#define HID_SPACE 0x2C

typedef struct {
    int clicks;
} counter;

static int counter_proc(ui_widget *w, int msg, void *arg)
{
    counter *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT: {
        char s[16];
        int cw, ch;
        ui_widget_rect(w, NULL, NULL, &cw, &ch);
        snprintf(s, sizeof s, "%d", c->clicks);
        int text = ui_widget_enabled(w) ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED;
        ui_draw_bevel(w, 0, 0, cw, ch, false);
        ui_draw_text(w, 4, (ch - ui_font_height(w)) / 2, s, ui_color(text), -1);
        if (ui_widget_has_focus(w))
            ui_draw_focus(w, 2, 2, cw - 4, ch - 4);
        return 1;
    }
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->inside) {
            c->clicks++;
            ui_widget_invalidate(w);
        }
        return 1;
    case UI_MSG_KEY_DOWN:
        if (((ui_key *)arg)->hid != HID_SPACE)
            return 0;
        c->clicks++;
        ui_widget_invalidate(w);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// A sunken panel: its children are clipped to it.
static int panel_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    int pw, ph;
    ui_widget_rect(w, NULL, NULL, &pw, &ph);
    ui_draw_rect(w, 0, 0, pw, ph, ui_color(UI_COLOR_FIELD), true);
    ui_draw_bevel(w, 0, 0, pw, ph, true);
    return 1;
}

static ui_widget *counter_new(ui_widget *parent, int x, int y)
{
    ui_widget *w = ui_widget_new(parent, counter_proc, x, y, 60, 24, sizeof(counter));
    if (w != NULL)
        ui_widget_set_flags(w, UI_FOCUSABLE);
    return w;
}

static void say(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    printf("uidemo: %s clicked\n", (const char *)user);
    fflush(stdout);
}

static void grow(ui_widget *w, int event, void *arg, void *user)
{
    static int n;
    char text[64];
    (void)event;
    (void)arg;
    (void)user;
    n++;
    snprintf(text, sizeof text, "Clicked %d time%s", n, n == 1 ? "" : "s");
    ui_widget_set_text(w, text);
}

static void buttons_window(void)
{
    ui_window *win = ui_window_new("Buttons", 300, 150, 0);
    if (win == NULL)
        return;
    ui_widget *label = ui_label_new(win, 10, 10, 280, 0, "A label of two lines,\ncentered");
    ui_label_set_align(label, UI_ALIGN_CENTER);
    ui_widget *ok = ui_button_new(win, 10, 55, 0, 0, "OK");
    ui_widget *cancel = ui_button_new(win, 90, 55, 0, 0, "Cancel");
    ui_widget *off = ui_button_new(win, 170, 55, 0, 0, "Disabled");
    ui_widget *auto_btn = ui_button_new(win, 10, 100, 0, 0, "Click me");
    ui_on(ok, UI_CLICKED, say, "OK");
    ui_on(cancel, UI_CLICKED, say, "Cancel");
    ui_on(auto_btn, UI_CLICKED, grow, NULL);
    ui_widget_enable(off, false);
    ui_window_set_default(win, ok);
    ui_window_set_cancel(win, cancel);
}

static void show_choices(ui_widget *w, int event, void *arg, void *user)
{
    ui_widget **p = user;   // check, group 1, group 2, label
    (void)w;
    (void)event;
    (void)arg;
    ui_widget *r1 = ui_radio_selected(p[1]), *r2 = ui_radio_selected(p[2]);
    char text[128];
    snprintf(text, sizeof text, "Check: %s\nSize: %s, color: %s",
             ui_check_get(p[0]) ? "on" : "off", r1 ? ui_widget_text(r1) : "none",
             r2 ? ui_widget_text(r2) : "none");
    ui_widget_set_text(p[3], text);
}

static void choices_window(void)
{
    static ui_widget *p[4];
    ui_window *win = ui_window_new("Choices", 300, 190, 0);
    if (win == NULL)
        return;
    p[0] = ui_check_new(win, 10, 10, 0, 0, "Enable stuff");
    ui_widget *off = ui_check_new(win, 10, 36, 0, 0, "Disabled one");
    p[1] = ui_widget_new(win, ui_default_proc, 150, 10, 130, 70, 0);
    p[2] = ui_widget_new(win, ui_default_proc, 10, 70, 130, 70, 0);
    p[3] = ui_label_new(win, 10, 150, 280, 0, "Check: off\nSize: none, color: none");
    ui_widget *radios[] = {
        ui_radio_new(p[1], 0, 0, 0, 0, "Small"), ui_radio_new(p[1], 0, 22, 0, 0, "Large"),
        ui_radio_new(p[2], 0, 0, 0, 0, "Red"), ui_radio_new(p[2], 0, 22, 0, 0, "Green"),
        ui_radio_new(p[2], 0, 44, 0, 0, "Blue"),
    };
    ui_check_set(off, true);
    ui_widget_enable(off, false);
    ui_radio_set(radios[0]);
    ui_radio_set(radios[2]);
    show_choices(NULL, 0, NULL, p);
    ui_on(p[0], UI_CHANGED, show_choices, p);
    for (size_t i = 0; i < sizeof radios / sizeof *radios; i++)
        ui_on(radios[i], UI_CHANGED, show_choices, p);
}

static void activated(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    printf("uidemo: %s: \"%s\"\n", (const char *)user, ui_widget_text(w));
}

// An Edit menu (task 9.2.13) acting on the window's focused widget. No
// shortcuts: Ctrl+X/C/V go to the field or area itself.
enum { EDIT_CUT = 1, EDIT_COPY, EDIT_PASTE, EDIT_SELECT_ALL };

static void edit_pick(ui_widget *win, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    static const ui_edit_cmd cmds[] = { UI_EDIT_CUT, UI_EDIT_COPY, UI_EDIT_PASTE,
                                        UI_EDIT_SELECT_ALL };
    int id = *(int *)arg;
    ui_widget *target = ui_window_focused(win);
    if (id < EDIT_CUT || id > EDIT_SELECT_ALL || target == NULL)
        return;
    int r = ui_widget_edit(target, cmds[id - 1]);
    printf("uidemo: Edit menu: %s\n", r == 1 ? "done" : r == 0 ? "not applicable" : "failed");
    fflush(stdout);
}

static void edit_menu(ui_window *win)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, EDIT_CUT, 0, 0, "Cut" },
        { 1, 0, EDIT_COPY, 0, 0, "Copy" },
        { 1, 0, EDIT_PASTE, 0, 0, "Paste" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, EDIT_SELECT_ALL, 0, 0, "Select All" },
    };
    ui_window_set_menu(win, items, sizeof items / sizeof items[0]);
    ui_on(win, UI_MENU, edit_pick, NULL);
}

static void fields_window(void)
{
    ui_window *win = ui_window_new("Fields", 260, 150, 0);
    if (win == NULL)
        return;
    ui_label_new(win, 10, 10, 0, 0, "Name (Enter prints it):");
    ui_widget *name = ui_field_new(win, 10, 26, 0, 0);
    ui_label_new(win, 10, 54, 0, 0, "Password:");
    ui_widget *pass = ui_field_new(win, 10, 70, 0, 0);
    ui_label_new(win, 10, 98, 0, 0, "Max 5 bytes:");
    ui_widget *five = ui_field_new(win, 120, 96, 70, 0);
    ui_widget *off = ui_field_new(win, 10, 122, 0, 0);
    ui_widget_set_text(name, "Ace of Clubs");
    ui_field_set_password(pass, true);
    ui_field_set_max_length(five, 5);
    ui_widget_set_text(off, "Disabled field");
    ui_widget_enable(off, false);
    ui_on(name, UI_ACTIVATE, activated, "name");
    ui_on(pass, UI_ACTIVATE, activated, "password");
    edit_menu(win);
}

static void show_scroll(ui_widget *w, int event, void *arg, void *user)
{
    char text[32];
    (void)event;
    (void)arg;
    snprintf(text, sizeof text, "Value: %d", ui_scroll_value(w));
    ui_widget_set_text(user, text);
}

// Scrollbars: a horizontal one (0..200, page 20, step 5) and a vertical one
// (0..50, page 10) with the value shown in a label; one disabled.
static void scroll_window(void)
{
    ui_window *win = ui_window_new("Scrollbars", 300, 150, 0);
    if (win == NULL)
        return;
    ui_widget *h_label = ui_label_new(win, 10, 40, 200, 0, "Value: 0");
    ui_widget *h = ui_scroll_new(win, 10, 10, 200, 0, false);
    ui_scroll_set(h, 0, 200, 20, 0);
    ui_scroll_set_step(h, 5);
    ui_on(h, UI_CHANGED, show_scroll, h_label);
    ui_widget *v_label = ui_label_new(win, 10, 70, 200, 0, "Value: 0");
    ui_widget *v = ui_scroll_new(win, 230, 10, 0, 130, true);
    ui_scroll_set(v, 0, 50, 10, 0);
    ui_on(v, UI_CHANGED, show_scroll, v_label);
    ui_widget *off = ui_scroll_new(win, 260, 10, 0, 130, true);
    ui_scroll_set(off, 0, 50, 10, 20);
    ui_widget_enable(off, false);
}

static void picked(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int n = ui_list_count(w), count = 0, first = -1;
    for (int i = 0; i < n; i++) {
        if (ui_list_is_selected(w, i)) {
            count++;
            first = first < 0 ? i : first;
        }
    }
    printf("uidemo: %s: %d selected, first %d\n", (const char *)user, count, first);
    fflush(stdout);
}

static void entered(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int cur = ui_list_current(w);
    printf("uidemo: %s: activated \"%s\" (data %ld)\n", (const char *)user,
           cur >= 0 ? ui_list_text(w, cur) : "", cur >= 0 ? (long)ui_list_data(w, cur) : 0L);
    fflush(stdout);
}

// List boxes: a single one of 30 rows (Enter or a double-click prints the
// row), a multiple one (Ctrl and Shift click, Shift+arrows, Ctrl+Space) and a
// disabled one.
static void sort_window(void);

static void list_window(void)
{
    ui_window *win = ui_window_new("Lists", 400, 150, 0);
    if (win == NULL)
        return;
    ui_widget *single = ui_list_new(win, 10, 10, 120, 130, 0);
    ui_widget *multi = ui_list_new(win, 140, 10, 120, 130, UI_LIST_MULTI);
    ui_widget *off = ui_list_new(win, 270, 10, 120, 130, 0);
    char text[32];
    for (int i = 0; i < 30; i++) {
        snprintf(text, sizeof text, "Single row %d", i);
        ui_list_add(single, text, i);
        snprintf(text, sizeof text, "Multi row %d", i);
        ui_list_add(multi, text, i);
    }
    for (int i = 0; i < 4; i++) {
        snprintf(text, sizeof text, "Disabled row %d", i);
        ui_list_add(off, text, i);
    }
    ui_list_select(off, 1, true);
    ui_widget_enable(off, false);
    ui_on(single, UI_CHANGED, picked, "single");
    ui_on(single, UI_ACTIVATE, entered, "single");
    ui_on(multi, UI_CHANGED, picked, "multi");
    sort_window();
}

// A list whose header sorts it: a click on a column orders the rows by it (the same column
// again reverses), the program does the sorting and shows the arrow with ui_list_set_sort.
static struct { const char *name; int size; } sort_rows[] = {
    { "pear", 30 }, { "apple", 4000 }, { "fig", 120 }, { "Banana", 75 }, { "cherry", 9 },
};
static int sort_col = -1;
static bool sort_desc;

static int sort_cmp(const void *pa, const void *pb)
{
    const typeof(sort_rows[0]) *a = pa, *b = pb;
    int c = sort_col == 1 ? (a->size > b->size) - (a->size < b->size) : strcasecmp(a->name, b->name);
    return sort_desc ? -c : c;
}

static void sort_header(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    int col = (int)(intptr_t)arg;
    sort_desc = col == sort_col ? !sort_desc : false;
    sort_col = col;
    qsort(sort_rows, sizeof sort_rows / sizeof sort_rows[0], sizeof sort_rows[0], sort_cmp);
    ui_list_clear(w);
    char text[48];
    for (size_t i = 0; i < sizeof sort_rows / sizeof sort_rows[0]; i++) {
        snprintf(text, sizeof text, "%s\t%d", sort_rows[i].name, sort_rows[i].size);
        ui_list_add(w, text, (int)i);
    }
    ui_list_set_sort(w, col, sort_desc);
}

static void sort_window(void)
{
    ui_window *win = ui_window_new("Sortable list", 260, 150, 0);
    if (win == NULL)
        return;
    ui_widget *l = ui_list_new(win, 10, 10, 240, 130, 0);
    ui_list_column cols[] = { { "Name", 0, UI_ALIGN_LEFT }, { "Size", 80, UI_ALIGN_RIGHT } };
    ui_list_set_columns(l, cols, 2);
    ui_on(l, UI_LIST_HEADER, sort_header, NULL);
    sort_header(l, UI_LIST_HEADER, (void *)(intptr_t)0, NULL);
}

static void color_picked(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int sel = ui_list_selected(w);
    char text[48];
    snprintf(text, sizeof text, "Picked: %s", sel >= 0 ? ui_list_text(w, sel) : "(none)");
    ui_widget_set_text(user, text);
    printf("uidemo: drop-down: %s\n", text);
    fflush(stdout);
}

// Drop-downs: five colors with a label for the pick, 40 items, one at the
// bottom of a tall window, and a disabled one.
static void dropdown_window(void)
{
    ui_window *win = ui_window_new("Drop-downs", 300, 400, 0);
    if (win == NULL)
        return;
    static const char *colors[] = { "Red", "Green", "Blue", "Yellow", "Magenta" };
    ui_widget *label = ui_label_new(win, 10, 40, 200, 0, "Picked: (none)");
    ui_widget *colorbox = ui_dropdown_new(win, 10, 10, 0, 0);
    for (int i = 0; i < 5; i++)
        ui_list_add(colorbox, colors[i], i);
    ui_on(colorbox, UI_CHANGED, color_picked, label);
    ui_widget *many = ui_dropdown_new(win, 10, 80, 150, 0);
    char text[32];
    for (int i = 0; i < 40; i++) {
        snprintf(text, sizeof text, "Item number %d", i);
        ui_list_add(many, text, i);
    }
    ui_list_select(many, 3, true);
    ui_widget *low = ui_dropdown_new(win, 10, 370, 0, 0);
    for (int i = 0; i < 5; i++)
        ui_list_add(low, colors[i], i);
    ui_dropdown_set_rows(low, 5);
    ui_widget *off = ui_dropdown_new(win, 10, 120, 0, 0);
    ui_list_add(off, "Disabled", 0);
    ui_list_select(off, 0, true);
    ui_widget_enable(off, false);
}

// Context menus (task 9.2.9): the window's background and a list box.
enum { CM_CUT = 1, CM_COPY, CM_PASTE, CM_WRAP, CM_RED, CM_GREEN, CM_OPEN, CM_REMOVE };
static bool wrap = true;

static void menu_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    if (event == UI_MENU_CLOSED) {
        printf("uidemo: %s: popup menu closed\n", (const char *)user);
        fflush(stdout);
        return;
    }
    int id = *(int *)arg;
    static const char *const names[] = { "?", "Cut", "Copy", "Paste", "Wrap", "Red", "Green",
                                         "Open", "Remove" };
    printf("uidemo: %s: picked %s\n", (const char *)user,
           id > 0 && id <= CM_REMOVE ? names[id] : "?");
    if (id == CM_WRAP)
        wrap = !wrap;
    if (id == CM_REMOVE && ui_list_selected(w) >= 0)
        ui_list_remove(w, ui_list_selected(w));
    fflush(stdout);
}

static void background_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_context *c = arg;
    const wm_menu_item items[] = {
        { 0, 0, CM_CUT, WM_MOD_CTRL, 'x', "Cut" },
        { 0, 0, CM_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 0, WM_MENU_DISABLED, CM_PASTE, WM_MOD_CTRL, 'v', "Paste" },
        { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 0, wrap ? WM_MENU_CHECKED : 0, CM_WRAP, 0, 0, "Wrap" },
        { 0, 0, 0, 0, 0, "Color" },
        { 1, 0, CM_RED, 0, 0, "Red" },
        { 1, 0, CM_GREEN, 0, 0, "Green" },
    };
    printf("uidemo: context menu at %d,%d%s\n", c->x, c->y, c->keyboard ? " (keyboard)" : "");
    fflush(stdout);
    ui_popup_menu(w, c->x, c->y, items, sizeof items / sizeof items[0]);
}

static void row_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_context *c = arg;
    int sel = ui_list_selected(w);
    const wm_menu_item items[] = {
        { 0, sel < 0 ? WM_MENU_DISABLED : 0, CM_OPEN, 0, 0, "Open" },
        { 0, sel < 0 ? WM_MENU_DISABLED : 0, CM_REMOVE, 0, 0, "Remove" },
    };
    ui_popup_menu(w, c->x, c->y, items, 2);
}

static void context_window(void)
{
    ui_window *win = ui_window_new("Context menus", 260, 170, 0);
    if (win == NULL)
        return;
    ui_label_new(win, 10, 10, 0, 0, "Right-click here, or Shift+F10");
    ui_on(win, UI_CONTEXT, background_menu, NULL);
    ui_on(win, UI_MENU, menu_pick, "window");
    ui_on(win, UI_MENU_CLOSED, menu_pick, "window");
    ui_widget *l = ui_list_new(win, 10, 40, 160, 120, 0);
    char text[32];
    for (int i = 0; i < 10; i++) {
        snprintf(text, sizeof text, "File %d.txt", i);
        ui_list_add(l, text, i);
    }
    ui_on(l, UI_CONTEXT, row_menu, NULL);
    ui_on(l, UI_MENU, menu_pick, "list");
    ui_on(l, UI_MENU_CLOSED, menu_pick, "list");
}

// A 16x16 FVB (4 bits per pixel, no transparency): concentric squares.
static int demo_slot = -1;

static void upload_demo_image(void)
{
    uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x += 2) {
            int dx0 = x < 8 ? 7 - x : x - 8, dx1 = x + 1 < 8 ? 6 - x : x - 7;
            int dy = y < 8 ? 7 - y : y - 8;
            int a = (dx0 > dy ? dx0 : dy) % 14 + 1, b = (dx1 > dy ? dx1 : dy) % 14 + 1;
            fvb[9 + y * 8 + x / 2] = (uint8_t)(a << 4 | b);
        }
    }
    if (demo_slot < 0)
        demo_slot = wm_image_alloc();
    if (demo_slot < 0 || wm_upload(demo_slot, fvb, sizeof fvb) < 0)
        perror("uidemo: image upload");
}

static void reupload(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_LOST)
        upload_demo_image();
}

static void auto_progress(int id, void *user)
{
    (void)id;
    ui_widget *bar = user;
    int v = ui_progress_value(bar);
    ui_progress_set(bar, v >= 100 ? 0 : v + 1);
}

typedef struct {
    ui_widget *bar;
    int step;
} stepper;

static void step_bar(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    stepper *s = user;
    if (event == UI_CLICKED)
        ui_progress_set(s->bar, ui_progress_value(s->bar) + s->step);
}

static void toggle_busy(ui_widget *w, int event, void *arg, void *user)
{
    static bool busy;
    (void)w;
    (void)arg;
    if (event != UI_CLICKED)
        return;
    busy = !busy;
    ui_progress_set_busy(user, busy);
}

static void group_window(void)
{
    static stepper minus, plus;
    ui_window *win = ui_window_new("Group, image, progress", 330, 330, 0);
    if (win == NULL)
        return;
    int fh = ui_font_height(win);
    upload_demo_image();
    ui_on(win, UI_LOST, reupload, NULL);

    ui_widget *g = ui_group_new(win, 10, 10, 150, 80, "Image");
    ui_widget *im = ui_image_new(g, 10, fh + 6, 60, 50, demo_slot, 16, 16);
    ui_image_set_frame(im, true);
    ui_widget *empty = ui_image_new(g, 80, fh + 6, 60, 50, -1, 0, 0);
    ui_image_set_frame(empty, true);

    ui_widget *pg = ui_group_new(win, 10, 100, 310, 150, "Progress");
    ui_widget *auto_bar = ui_progress_new(pg, 10, fh + 6, 290, 18);
    ui_progress_set_text(auto_bar, true);
    ui_timer(100, true, auto_progress, auto_bar);
    ui_widget *range_bar = ui_progress_new(pg, 10, fh + 34, 200, 18);
    ui_progress_set_range(range_bar, -50, 50);
    ui_progress_set(range_bar, 0);
    ui_progress_set_text(range_bar, true);
    minus = (stepper){ range_bar, -10 };
    plus = (stepper){ range_bar, 10 };
    ui_on(ui_button_new(pg, 220, fh + 32, 36, 22, "-10"), UI_CLICKED, step_bar, &minus);
    ui_on(ui_button_new(pg, 262, fh + 32, 36, 22, "+10"), UI_CLICKED, step_bar, &plus);
    ui_widget *busy_bar = ui_progress_new(pg, 10, fh + 64, 200, 18);
    ui_on(ui_button_new(pg, 220, fh + 62, 80, 22, "Busy"), UI_CLICKED, toggle_busy, busy_bar);

    ui_widget *r1 = ui_group_new(win, 10, 260, 150, 60, "Size");
    ui_radio_new(r1, 10, fh + 4, 0, 0, "Small");
    ui_radio_new(r1, 10, fh + 24, 0, 0, "Large");
    ui_widget *r2 = ui_group_new(win, 170, 260, 150, 60, "Color");
    ui_radio_new(r2, 10, fh + 4, 0, 0, "Red");
    ui_radio_new(r2, 10, fh + 24, 0, 0, "Blue");
}

static void notes_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    printf("uidemo: %s: \"%s\"\n", (const char *)user, ui_widget_text(w));
    fflush(stdout);
}

static void log_tick(int id, void *user)
{
    static int n;
    char line[48];
    (void)id;
    snprintf(line, sizeof line, "tick %d\n", ++n);
    ui_area_append(user, line);
}

static void area_window(void)
{
    ui_window *win = ui_window_new("Text areas", 400, 330, 0);
    if (win == NULL)
        return;
    ui_label_new(win, 10, 8, 0, 0, "Notes (Ctrl+Enter prints):");
    ui_widget *notes = ui_area_new(win, 10, 24, 380, 100, 0);
    ui_widget_set_text(notes, "Type here. A long line wraps at the edge of the area, and\ttabs line up.\n\nCtrl+Tab moves the focus.");
    ui_on(notes, UI_ACTIVATE, notes_done, "notes");
    ui_label_new(win, 10, 132, 0, 0, "No wrap:");
    ui_widget *wide = ui_area_new(win, 10, 148, 380, 70, UI_AREA_NOWRAP);
    ui_widget_set_text(wide, "A line much longer than the area, so the horizontal scrollbar shows up and the view follows the cursor.\nShort.\nAnother long long long long long long long long long long long long line.");
    ui_label_new(win, 10, 226, 0, 0, "Log (read-only, 1 KB):");
    ui_widget *log = ui_area_new(win, 10, 242, 380, 78, 0);
    ui_area_set_readonly(log, true);
    ui_area_set_max_length(log, 1024);
    ui_timer(1000, true, log_tick, log);
    edit_menu(win);
}

// ---- Hex view (9.16a1) -----------------------------------------------------------

static void hex_cursor(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    size_t a, b;
    char line[64];
    ui_hex_selection(w, &a, &b);
    snprintf(line, sizeof line, "cursor %zu, selection %zu..%zu", b, a, b);
    ui_widget_set_text(user, line);
}

// The view of this program's own first 4 KB.
static void hex_window(void)
{
    ui_window *win = ui_window_new("Hex view", 600, 180, 0);
    if (win == NULL)
        return;
    ui_label_new(win, 10, 8, 0, 0, "The first 4 KB of /sys/demos/uidemo (Tab: hex/ASCII pane):");
    ui_widget *hex = ui_hex_new(win, 10, 26, 0, 0);
    ui_widget *info = ui_label_new(win, 10, 150, 570, 0, "");
    if (hex == NULL || info == NULL)
        return;
    uint8_t buf[4096];
    size_t n = 0;
    FILE *f = fopen("/sys/demos/uidemo", "rb");
    if (f != NULL) {
        n = fread(buf, 1, sizeof buf, f);
        fclose(f);
    }
    ui_hex_set_data(hex, buf, n);
    ui_on(hex, UI_HEX_CURSOR, hex_cursor, info);
    edit_menu(win);
}

// ---- Dialogs (9.2.12a) -------------------------------------------------------

static ui_widget *dialog_label;

static void dialog_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_dialog_end(ui_widget_window(w), (int)(intptr_t)user);
}

static const char *result_name(int r)
{
    return r == UI_ID_OK ? "OK" : r == UI_ID_CANCEL ? "Cancel" : r == UI_ID_YES ? "Yes"
           : r == UI_ID_NO ? "No" : r < 0 ? "aborted" : "?";
}

static void show_result(const char *what, int r)
{
    char text[64];
    snprintf(text, sizeof text, "%s: %s", what, result_name(r));
    ui_widget_set_text(dialog_label, text);
}

// A dialog over owner with a line of text and OK / Cancel (Enter / Esc).
static ui_window *ok_cancel(ui_window *owner, const char *title, const char *text)
{
    ui_window *d = ui_dialog_new(owner, title, 240, 90, 0);
    if (d == NULL)
        return NULL;
    ui_label_new(d, 10, 10, 220, 0, text);
    ui_widget *ok = ui_button_new(d, 70, 55, 70, 0, "OK");
    ui_widget *cancel = ui_button_new(d, 150, 55, 70, 0, "Cancel");
    ui_on(ok, UI_CLICKED, dialog_button, (void *)(intptr_t)UI_ID_OK);
    ui_on(cancel, UI_CLICKED, dialog_button, (void *)(intptr_t)UI_ID_CANCEL);
    ui_window_set_default(d, ok);
    ui_window_set_cancel(d, cancel);
    return d;
}

static void async_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    show_result("Custom", *(int *)arg);
}

static void open_async(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_window *d = ok_cancel(ui_widget_window(w), "Custom dialog", "An asynchronous dialog.");
    if (d != NULL)
        ui_on(d, UI_DIALOG_DONE, async_done, NULL);
}

static void run_inner(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_window *d = ok_cancel(ui_widget_window(w), "Inner dialog", "Over the first one.");
    if (d != NULL)
        show_result("Inner", ui_dialog_run(d));
}

static void run_nested(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_window *d = ok_cancel(ui_widget_window(w), "Outer dialog", "Run with ui_dialog_run.");
    if (d == NULL)
        return;
    ui_widget *more = ui_button_new(d, 10, 55, 50, 0, "More");
    ui_on(more, UI_CLICKED, run_inner, NULL);
    ui_widget_set_text(dialog_label, "Inner: none");
    int r = ui_dialog_run(d);
    char text[64];
    snprintf(text, sizeof text, "%s; outer: %s", ui_widget_text(dialog_label), result_name(r));
    ui_widget_set_text(dialog_label, text);
}

// Message boxes: user is the flags.
static void open_msgbox(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    static const char *text = "Replace the existing file?\nIt has unsaved changes, and a long "
                              "line that has to wrap at a word, not in the middle.";
    show_result("Message box", ui_message_box_run(ui_widget_window(w), "Message box", text,
                                                  (unsigned)(uintptr_t)user));
}

static void open_input(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    char buf[64];
    int r = ui_input_box_run(ui_widget_window(w), user != NULL ? "Password" : "Input box",
                             user != NULL ? "Password:" : "Your name:", user != NULL ? NULL : "Ada",
                             user != NULL ? UI_IB_PASSWORD : 0, buf, sizeof buf);
    char text[96];
    if (r == UI_ID_OK)
        snprintf(text, sizeof text, "Input: OK \"%s\"", buf);
    else
        snprintf(text, sizeof text, "Input: %s", result_name(r));
    ui_widget_set_text(dialog_label, text);
}

static char sample_font[128] = "0";

static void open_font(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    char font[sizeof sample_font];
    snprintf(font, sizeof font, "%s", sample_font);
    int r = ui_font_dialog_run(ui_widget_window(w), "Font", font, sizeof font);
    if (r == UI_ID_OK)
        snprintf(sample_font, sizeof sample_font, "%s", font);
    ui_widget *label = user;
    int slot = ui_font_load(sample_font);
    ui_widget_set_font(label, slot >= 0 ? slot : 0);
    ui_widget_set_text(label, r == UI_ID_OK ? "Font: OK, this is the sample" : "Font: not changed");
}

static void open_file(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    static char path[256];
    int what = (int)(intptr_t)user;   // 0 open, 1 save, 2 folder
    ui_file_mode mode = what == 2 ? UI_FILE_FOLDER : what == 1 ? UI_FILE_SAVE : UI_FILE_OPEN;
    int r = ui_file_dialog_run(ui_widget_window(w), mode, NULL,
                               what == 2 ? NULL : "Lua|*.lua|Markdown|*.md;*.markdown|All files|*",
                               path, sizeof path);
    char text[300];
    if (r == UI_ID_OK)
        snprintf(text, sizeof text, "%s: %s", what == 2 ? "Folder" : what == 1 ? "Save" : "Open", path);
    else
        snprintf(text, sizeof text, "File: %s", r < 0 ? strerror(errno) : result_name(r));
    ui_message_box_run(ui_widget_window(w), "File dialog", text, UI_MB_OK | UI_MB_INFO);
}

// Find dialog (9.4d2): a plain forward search over a text area, to show the use.
static void on_find(ui_widget *dlg, int event, void *arg, void *user)
{
    (void)dlg;
    if (event != UI_FIND)
        return;
    const ui_find_req *r = arg;
    ui_widget *area = user;
    const char *text = ui_widget_text(area);
    size_t from = 0, s, e;
    if (ui_area_selection(area, &s, &e) == 0)
        from = e;
    const char *hit = NULL;
    for (int pass = 0; pass < 2 && hit == NULL; pass++) {
        const char *p = text + (pass == 0 ? from : 0);
        for (; *p != '\0' && hit == NULL; p++) {
            size_t n = strlen(r->what);
            if ((r->flags & UI_FIND_CASE) ? strncmp(p, r->what, n) == 0
                                          : strncasecmp(p, r->what, n) == 0)
                hit = p;
        }
        if (!(r->flags & UI_FIND_WRAP))
            break;
    }
    if (hit != NULL)
        ui_area_select(area, (size_t)(hit - text), (size_t)(hit - text) + strlen(r->what));
    else
        ui_message_box_run(ui_widget_window(dlg), "Find", "Not found", UI_MB_OK | UI_MB_INFO);
}

static void open_find(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    static ui_find_req req;
    ui_find_dialog_run(ui_widget_window(w), false, &req,
                       on_find, user);
}

static void dialogs_window(void)
{
    ui_window *win = ui_window_new("Dialogs", 300, 370, 0);
    if (win == NULL)
        return;
    ui_widget *custom = ui_button_new(win, 10, 10, 130, 0, "Custom dialog");
    ui_widget *nested = ui_button_new(win, 150, 10, 140, 0, "Nested (run)");
    ui_on(custom, UI_CLICKED, open_async, NULL);
    ui_on(nested, UI_CLICKED, run_nested, NULL);
    static const struct {
        const char *label;
        unsigned flags;
    } boxes[] = {
        { "OK, info", UI_MB_OK | UI_MB_INFO },
        { "OK/Cancel, question", UI_MB_OK_CANCEL | UI_MB_QUESTION },
        { "Yes/No, warning", UI_MB_YES_NO | UI_MB_WARNING },
        { "Yes/No/Cancel, error", UI_MB_YES_NO_CANCEL | UI_MB_ERROR | UI_MB_DEFAULT2 },
        { "No icon", UI_MB_OK },
    };
    for (size_t i = 0; i < sizeof boxes / sizeof boxes[0]; i++) {
        ui_widget *b = ui_button_new(win, 10 + (int)(i % 2) * 140, 45 + (int)(i / 2) * 30, 130, 0,
                                     boxes[i].label);
        ui_on(b, UI_CLICKED, open_msgbox, (void *)(uintptr_t)boxes[i].flags);
    }
    ui_widget *in = ui_button_new(win, 150, 105 + 30, 140, 0, "Input box");
    ui_widget *pw = ui_button_new(win, 10, 105 + 30, 130, 0, "Password box");
    ui_on(in, UI_CLICKED, open_input, NULL);
    ui_on(pw, UI_CLICKED, open_input, (void *)1);
    dialog_label = ui_label_new(win, 10, 200, 280, 0, "No dialog yet");
    ui_widget *fb = ui_button_new(win, 10, 105 + 60, 130, 0, "Font...");
    ui_widget *sample = ui_label_new(win, 10, 105 + 60 + 30, 280, 0, "Sample text");
    ui_on(fb, UI_CLICKED, open_font, sample);
    ui_widget *ob = ui_button_new(win, 10, 235, 130, 0, "Open file...");
    ui_widget *sb = ui_button_new(win, 150, 235, 140, 0, "Save file...");
    ui_on(ob, UI_CLICKED, open_file, NULL);
    ui_on(sb, UI_CLICKED, open_file, (void *)1);
    ui_widget *fob = ui_button_new(win, 10, 265, 130, 0, "Select folder...");
    ui_on(fob, UI_CLICKED, open_file, (void *)2);
    ui_widget *area = ui_area_new(win, 10, 300, 280, 60, 0);
    ui_widget_set_text(area, "The quick brown fox jumps over the lazy dog.\nFind the fox again.");
    ui_widget *fib = ui_button_new(win, 150, 265, 140, 0, "Find...");
    ui_on(fib, UI_CLICKED, open_find, area);
}

// Tree view (9.2.17b): a fake file system. Each entry names its parent
// (-1: the top level); a folder's children are added only when it opens.
static const struct {
    const char *name;
    int parent;
    bool folder;
} fake_fs[] = {
    {"home", -1, true},     // 0
    {"sys", -1, true},      // 1
    {"empty", -1, true},    // 2: no children, turns into a leaf
    {"readme.txt", -1, false},
    {"andre", 0, true},     // 4
    {"guest", 0, true},     // 5
    {"notes.txt", 4, false},
    {"projects", 4, true},  // 7
    {"ace.c", 7, false},
    {"ace.h", 7, false},
    {"Makefile", 7, false},
    {"todo.md", 5, false},
    {"sh", 1, false},
    {"lua", 1, false},
    {"tests", 1, true},     // 14
    {"uidemo", 14, false},
    {"uitest", 14, false},
};
#define FAKE_FS_N (int)(sizeof fake_fs / sizeof fake_fs[0])

// Two 16x16 icons (4 bits per pixel, color 0 transparent): a folder and a
// sheet of paper. Uploaded again after kshell (UI_LOST).
static int folder_slot = -1, file_slot = -1;

static void upload_tree_icons(void)
{
    uint8_t folder[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };
    uint8_t file[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int f = 0, g = 0;
            if (y >= 3 && y <= 13 && x >= 1 && x <= 14)   // the folder: body, with a tab
                f = y == 3 || y == 13 || x == 1 || x == 14 ? 0 : 14;
            if (y >= 4 && y <= 5 && x >= 1 && x <= 6)
                f = 14;
            if (y >= 1 && y <= 14 && x >= 3 && x <= 12)   // the sheet
                g = y == 1 || y == 14 || x == 3 || x == 12 ? 0 : 15;
            if (g == 15 && (y == 5 || y == 7 || y == 9 || y == 11) && x >= 5 && x <= 10)
                g = 8;
            if (x % 2 == 0) {
                folder[9 + y * 8 + x / 2] |= (uint8_t)(f << 4);
                file[9 + y * 8 + x / 2] |= (uint8_t)(g << 4);
            } else {
                folder[9 + y * 8 + x / 2] |= (uint8_t)f;
                file[9 + y * 8 + x / 2] |= (uint8_t)g;
            }
        }
    }
    if (folder_slot < 0)
        folder_slot = wm_image_alloc();
    if (file_slot < 0)
        file_slot = wm_image_alloc();
    if (folder_slot < 0 || file_slot < 0 || wm_upload(folder_slot, folder, sizeof folder) < 0
        || wm_upload(file_slot, file, sizeof file) < 0)
        perror("uidemo: tree icons upload");
}

static void tree_reupload(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_LOST)
        upload_tree_icons();
}

// Add the entries under `parent` (-1: the top level) as children of node.
static void fs_fill(ui_widget *t, ui_tree_node *node, int parent)
{
    for (int i = 0; i < FAKE_FS_N; i++) {
        if (fake_fs[i].parent != parent)
            continue;
        ui_tree_node *n = ui_tree_add(t, node, fake_fs[i].name, i);
        if (n == NULL)
            continue;
        ui_tree_set_icon(t, n, fake_fs[i].folder ? folder_slot : file_slot);
        if (fake_fs[i].folder)
            ui_tree_set_expandable(t, n, true);
    }
}

static void tree_expand(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_tree_node *n = arg;
    fs_fill(w, n, (int)ui_tree_data(w, n));
}

// The node's path into buf: "/home/andre/notes.txt" (cut to fit).
static void tree_path(ui_widget *t, ui_tree_node *n, char *buf, size_t size)
{
    ui_tree_node *chain[16];
    int depth = 0;
    for (; n != NULL && depth < 16; n = ui_tree_parent(t, n))
        chain[depth++] = n;
    size_t len = 0;
    buf[0] = '\0';
    while (depth-- > 0 && len + 1 < size) {
        buf[len++] = '/';
        const char *name = ui_tree_text(t, chain[depth]);
        size_t k = strlen(name);
        if (k > size - 1 - len)
            k = size - 1 - len;
        memcpy(buf + len, name, k);
        len += k;
    }
    buf[len] = '\0';
}

static void tree_selected(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    char path[128], text[160];
    ui_tree_node *n = ui_tree_selected(w);
    if (n != NULL)
        tree_path(w, n, path, sizeof path);
    snprintf(text, sizeof text, "Selected: %s", n != NULL ? path : "(none)");
    ui_widget_set_text(user, text);
}

static void tree_activated(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    char path[128];
    ui_tree_node *n = ui_tree_selected(w);
    if (n == NULL)
        return;
    tree_path(w, n, path, sizeof path);
    printf("uidemo: tree: activated %s\n", path);
    fflush(stdout);
}

static void tree_window(void)
{
    ui_window *win = ui_window_new("Tree", 260, 200, 0);
    if (win == NULL)
        return;
    ui_widget *t = ui_tree_new(win, 10, 10, 240, 150);
    ui_widget *label = ui_label_new(win, 10, 170, 240, 0, "Selected: (none)");
    if (t == NULL)
        return;
    upload_tree_icons();
    ui_on(win, UI_LOST, tree_reupload, NULL);
    ui_tree_set_icon_size(t, 16, 16);
    fs_fill(t, NULL, -1);
    ui_on(t, UI_EXPAND, tree_expand, NULL);
    ui_on(t, UI_CHANGED, tree_selected, label);
    ui_on(t, UI_ACTIVATE, tree_activated, NULL);
}

static void counters_window(void)
{
    ui_window *win = ui_window_new("Widgets", 300, 160, 0);
    if (win == NULL)
        return;
    counter_new(win, 10, 10);
    counter_new(win, 80, 10);
    ui_widget *off = counter_new(win, 150, 10);
    ui_widget_enable(off, false);
    ui_widget *panel = ui_widget_new(win, panel_proc, 10, 50, 120, 60, 0);
    counter_new(panel, 80, 20);   // half outside the panel: clipped
    counter_new(panel, 10, 10);
}

// 9.2.18c: a Markdown view with a page using every feature. The "#top" link
// jumps in the page (the program decides: the view only reports links); any
// other link is shown in the label under the view.
static const char md_sample[] =
    "# Markdown view\n\n"
    "Text with **bold**, *italic*, ***both***, ~~strikethrough~~, `inline code` and a\n"
    "[link to the end](#the-end). An [external link](https://example.com/page) is\n"
    "shown below the view. Tab moves between links, Enter follows one.\n\n"
    "## Headings\n\n### Level 3\n\n#### Level 4 (dim)\n\n##### Level 5\n\n###### Level 6\n\n"
    "## Lists\n\n- one\n- two\n  - nested\n    - deeper\n      - deepest\n"
    "- three\n\n1. first\n2. second\n10. tenth\n\n- [x] done\n- [ ] to do\n\n"
    "## Quote, code and rule\n\n> A quote with *style*\n>\n> > and a nested one\n\n"
    "```c\nint main(void)\n{\n\treturn 0; /* a tab, and a rather long line that goes past the window's edge */\n}\n```\n\n---\n\n"
    "## Table\n\n| Name | Qty | Notes |\n|:-----|:---:|------:|\n| apple | 3 | a long note that makes the table wider than the window |\n| fig | 12 | short |\n\n"
    "## Image and HTML\n\n![a picture](pic.png)\n\n<b>raw HTML is shown as text</b>\n\n"
    "## The end\n\nThe last paragraph. [Back to the top](#markdown-view).\n";

static void md_link(ui_widget *md, int event, void *arg, void *user)
{
    (void)event;
    const char *target = ((const ui_view_link *)arg)->target;
    if (target[0] == '#')
        ui_view_scroll_to_anchor(md, target + 1);
    else
        ui_widget_set_text(user, target);
}

// UI_FORM of the HTML window: the label shows what would be sent.
static void html_form(ui_widget *v, int event, void *arg, void *user)
{
    (void)v;
    (void)event;
    const ui_view_submit *f = arg;
    char text[300];
    snprintf(text, sizeof text, "%s %s: %s", f->method, f->action, f->data);
    ui_widget_set_text(user, text);
}

static ui_widget *md_view, *md_label;

static void md_resized(ui_widget *win, int event, void *arg, void *user)
{
    (void)win;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    ui_widget_move(md_view, 10, 10, s->w - 20, s->h - 42);
    ui_widget_move(md_label, 10, s->h - 26, s->w - 20, ui_font_height(md_label));
}

static void markdown_window(void)
{
    ui_window *win = ui_window_new("Markdown", 420, 330, UI_RESIZABLE);
    if (win == NULL)
        return;
    ui_widget *label = ui_label_new(win, 10, 304, 400, 0, "(external links show here)");
    ui_widget *md = ui_view_new(win, 10, 10, 400, 288, 0);
    if (md == NULL || label == NULL)
        return;
    ui_view_set_markdown(md, md_sample, sizeof md_sample - 1);
    ui_on(md, UI_LINK, md_link, label);
    md_view = md;
    md_label = label;
    ui_on(win, UI_RESIZED, md_resized, NULL);
}

// 17.3d1: the same view showing a short HTML page (links go to the label, "#" ones scroll).
static const char html_sample[] =
    "<html><head><title>HTML page</title></head><body>"
    "<h1 id=top>An HTML page</h1>"
    "<p>Text with <b>bold</b>, <i>italic</i>, <code>code</code> and a <a href=\"#end\">link to the end</a>. "
    "An <a href=\"https://example.com/\">external link</a> shows in the label.</p>"
    "<p align=center>A centered paragraph.</p><p align=right>A right-aligned one.</p>"
    "<ul><li>one<li>two<ul><li>nested</ul></ul>"
    "<dl><dt>Term<dd>its definition</dl>"
    "<pre>int x = 1;\nint y = 2;</pre>"
    "<table><tr><th>Name<th>Qty<tr><td>apple<td>3<tr><td>fig<td>12</table>"
    "<p hidden>this must not show</p><hr>"
    "<form action=\"/search\"><p>Search: <input name=q size=12> <input type=checkbox name=exact checked> exact "
    "<select name=in><option value=a>All<option value=t>Titles</select> <input type=submit value=Go></p></form>"
    "<h2 id=end>The end</h2><p><a href=\"#top\">Back to the top</a></p></body></html>";

static void html_window(void)
{
    ui_window *win = ui_window_new("HTML", 420, 330, UI_RESIZABLE);
    if (win == NULL)
        return;
    ui_widget *label = ui_label_new(win, 10, 304, 400, 0, "(external links show here)");
    ui_widget *v = ui_view_new(win, 10, 10, 400, 288, 0);
    if (v == NULL || label == NULL)
        return;
    ui_view_set_html(v, html_sample, sizeof html_sample - 1, NULL);
    ui_window_set_title(win, ui_view_title(v));
    ui_on(v, UI_LINK, md_link, label);
    ui_on(v, UI_FORM, html_form, label);
    md_view = v;
    md_label = label;
    ui_on(win, UI_RESIZED, md_resized, NULL);
}

// 9.2.19a2: the code editor on a few hundred lines of Lua. The label under it
// shows the cursor and "modified"; Ctrl+F asks for a word and finds it (F3
// and Shift+F3 find it again).
static ui_widget *code_view, *code_label, *code_lang, *code_fold_btn, *code_unfold_btn;
static ui_widget *code_vi_check, *code_vi_label;   // 9.2.19c3

static char *code_sample(void)
{
    static const char head[] =
        "-- A sample Lua file for the code editor: brackets (), [], {} match,\n"
        "-- tabs and spaces line up, and this comment line is long enough to need the horizontal scrollbar of the editor.\n"
        "local M = {}\n\n";
    static const char fn[] =
        "-- Function %d\n"
        "function M.f%d(list, n)\n"
        "\tlocal total = 0\n"
        "\tfor i = 1, #list do\n"
        "\t\tif list[i] > n then\n"
        "\t\t\ttotal = total + list[i] * %d\n"
        "\t\tend\n"
        "\tend\n"
        "\treturn { sum = total, name = \"f%d\" }\n"
        "end\n\n";
    size_t size = sizeof head + 32 * (sizeof fn + 32) + 16;
    char *s = malloc(size);
    if (s == NULL)
        return NULL;
    size_t len = (size_t)snprintf(s, size, "%s", head);
    for (int i = 1; i <= 32; i++)
        len += (size_t)snprintf(s + len, size - len, fn, i, i, i, i);
    snprintf(s + len, size - len, "return M\n");
    return s;
}

// 9.2.19b: a sample for each language the highlighter knows.
static const char *const code_c_sample =
    "#include <stdio.h>\n#define MAX(a, b) ((a) > (b) ? (a) : (b))\n\n"
    "/* A block comment\n   over two lines. */\n"
    "static int count(const char *s, char c)\n{\n"
    "\tint n = 0;   // plain comment\n"
    "\tfor (; *s != '\\0'; s++)\n\t\tif (*s == c)\n\t\t\tn += 0x10 + 1.5f > 3;\n"
    "\tprintf(\"%d (not a bracket: ]\\n\", n);\n\treturn n;\n}\n";
static const char *const code_md_sample =
    "# A Markdown file\n\nSetext heading\n=============\n\n"
    "Some *emphasis*, **strong text**, `inline code` and a [link](http://x.org),\n"
    "or <http://example.org>. snake_case_name stays plain.\n\n"
    "- a list item\n1. a numbered one\n> a quote\n\n"
    "```lua\nlocal x = (1 + 2\n```\n";

static void code_status(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_code_pos p = { 0, 0 };
    ui_code_cursor(w, &p);
    char text[64];
    snprintf(text, sizeof text, "Ln %d, Col %d%s", p.line + 1, p.col + 1,
             ui_code_modified(w) ? "  modified" : "");
    ui_widget_set_text(code_label, text);
}

// 9.2.19c3: the vi check box, its status label (mode, command line, message)
// and the ex commands the widget hands over (:q closes the window).
static void code_vi_toggle(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_code_set_vi(code_view, ui_check_get(w));
    if (!ui_code_vi(code_view))
        ui_widget_set_text(code_vi_label, "");
    ui_widget_focus(code_view);
}

static void code_vi_status(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    static const char *const modes[] = { "NORMAL", "INSERT", "REPLACE", "VISUAL", "V-LINE",
                                         "PENDING", "" };
    const ui_code_vi_info *s = arg;
    char text[300];
    if (!ui_code_vi(code_view))
        text[0] = '\0';
    else if (s->mode == UI_CODE_VI_CMDLINE)
        snprintf(text, sizeof text, "%s", s->cmdline);
    else if (s->message[0] != '\0')
        snprintf(text, sizeof text, "%s", s->message);
    else
        snprintf(text, sizeof text, "-- %s --", modes[s->mode]);
    ui_widget_set_text(code_vi_label, text);
}

static void code_vi_command(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const char *cmd = arg;
    if (strcmp(cmd, "q") == 0 || strcmp(cmd, "q!") == 0)
        ui_widget_destroy(ui_widget_window(w));
    else if (strcmp(cmd, "w") == 0)
        ui_code_set_modified(w, false);
    else
        ui_widget_set_text(code_vi_label, "Not an editor command");
}

static void code_find(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    char buf[64];
    if (ui_input_box_run(ui_widget_window(w), "Find", "Find:", "total", 0, buf, sizeof buf)
            != UI_ID_OK || buf[0] == '\0')
        return;
    if (ui_code_find(w, buf, 0) == 1)
        code_status(w, 0, NULL, NULL);
    else
        ui_widget_set_text(code_label, "Not found");
}

static void code_lang_picked(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    static const char *const names[] = { NULL, "lua", "c", "markdown" };
    int i = ui_list_selected(dd);
    if (i < 0 || i > 3)
        return;
    if (i == 1) {
        char *s = code_sample();
        if (s != NULL)
            ui_widget_set_text(code_view, s);
        free(s);
    } else if (i > 1) {
        ui_widget_set_text(code_view, i == 2 ? code_c_sample : code_md_sample);
    }
    ui_code_set_language(code_view, names[i]);
    code_status(code_view, 0, NULL, NULL);
}

// 9.2.19d: fold every region, or open them all.
static void code_fold_all(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    ui_code_fold_all(code_view, user != NULL);
    code_status(code_view, 0, NULL, NULL);
}

static void code_resized(ui_widget *win, int event, void *arg, void *user)
{
    (void)win;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    ui_widget_move(code_view, 10, 10, s->w - 20, s->h - 62);
    ui_widget_move(code_vi_check, 10, s->h - 52, 80, 0);
    ui_widget_move(code_vi_label, 100, s->h - 50, s->w - 110, ui_font_height(code_vi_label));
    ui_widget_move(code_label, 10, s->h - 26, s->w - 380, ui_font_height(code_label));
    ui_widget_move(code_fold_btn, s->w - 360, s->h - 30, 110, 0);
    ui_widget_move(code_unfold_btn, s->w - 240, s->h - 30, 110, 0);
    ui_widget_move(code_lang, s->w - 120, s->h - 30, 110, 0);
}

static void code_window(void)
{
    ui_window *win = ui_window_new("Code editor", 460, 350, UI_RESIZABLE);
    if (win == NULL)
        return;
    code_label = ui_label_new(win, 10, 324, 80, 0, "Ln 1, Col 1");
    code_vi_check = ui_check_new(win, 10, 298, 80, 0, "vi mode");
    code_vi_label = ui_label_new(win, 100, 300, 350, 0, "");
    if (code_vi_check != NULL)
        ui_on(code_vi_check, UI_CHANGED, code_vi_toggle, NULL);
    code_fold_btn = ui_button_new(win, 100, 320, 110, 0, "Fold all");
    code_unfold_btn = ui_button_new(win, 220, 320, 110, 0, "Unfold all");
    if (code_fold_btn != NULL && code_unfold_btn != NULL) {
        ui_on(code_fold_btn, UI_CLICKED, code_fold_all, code_fold_btn);
        ui_on(code_unfold_btn, UI_CLICKED, code_fold_all, NULL);
    }
    code_lang = ui_dropdown_new(win, 340, 320, 110, 0);
    if (code_lang != NULL) {
        ui_list_add(code_lang, "No language", 0);
        ui_list_add(code_lang, "Lua", 1);
        ui_list_add(code_lang, "C", 2);
        ui_list_add(code_lang, "Markdown", 3);
        ui_on(code_lang, UI_CHANGED, code_lang_picked, NULL);
    }
    code_view = ui_code_new(win, 10, 10, 440, 284, 0);
    char *text = code_sample();
    if (code_view == NULL || code_label == NULL || code_vi_check == NULL || code_vi_label == NULL
        || text == NULL) {
        free(text);
        return;
    }
    ui_widget_set_text(code_view, text);
    free(text);
    if (code_lang != NULL)
        ui_list_select(code_lang, 1, true);
    ui_code_set_language(code_view, "lua");
    ui_on(code_view, UI_CODE_CURSOR, code_status, NULL);
    ui_on(code_view, UI_CHANGED, code_status, NULL);
    ui_on(code_view, UI_CODE_FIND, code_find, NULL);
    ui_on(code_view, UI_CODE_VI_STATUS, code_vi_status, NULL);
    ui_on(code_view, UI_CODE_COMMAND, code_vi_command, NULL);
    ui_on(win, UI_RESIZED, code_resized, NULL);
}

// "Split" window (task 9.5b): the program lays out each pane's label when
// UI_SPLIT_LAYOUT comes.
static ui_widget *split_outer, *split_inner, *split_labels[3];

static void split_layout(ui_widget *s, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    int n = s == split_outer ? 0 : 1;
    for (int p = 0; p < 2; p++) {
        int k = n == 0 ? 0 : p + 1;
        if (n == 0 && p == 1) {
            // The right pane holds the inner split: fill it.
            int w, h;
            ui_widget_rect(ui_split_pane(s, 1), NULL, NULL, &w, &h);
            ui_widget_move(split_inner, 0, 0, w, h);
            continue;
        }
        int w, h;
        ui_widget_rect(ui_split_pane(s, p), NULL, NULL, &w, &h);
        ui_widget_move(split_labels[k], 4, 4, w - 8 > 0 ? w - 8 : 0, 18);
    }
}

static void split_window(void)
{
    ui_window *win = ui_window_new("Split", 320, 200, 0);
    if (win == NULL)
        return;
    split_outer = ui_split_new(win, 5, 5, 310, 190, UI_SPLIT_LEFT_RIGHT);
    ui_widget *right = ui_split_pane(split_outer, 1);
    split_inner = ui_split_new(right, 0, 0, 100, 100, UI_SPLIT_TOP_BOTTOM);
    split_labels[0] = ui_label_new(ui_split_pane(split_outer, 0), 4, 4, 60, 18, "Left");
    split_labels[1] = ui_label_new(ui_split_pane(split_inner, 0), 4, 4, 60, 18, "Top");
    split_labels[2] = ui_label_new(ui_split_pane(split_inner, 1), 4, 4, 60, 18, "Bottom");
    ui_on(split_outer, UI_SPLIT_LAYOUT, split_layout, NULL);
    ui_on(split_inner, UI_SPLIT_LAYOUT, split_layout, NULL);
    ui_split_set_size(split_outer, 100);
}

// "Tabs" window (task 9.5a): a tab strip over three pages shown and hidden by
// UI_CHANGED; the second tab is closable and modified, "Many" adds 12 tabs
// to show the scroll arrows, "Close" in each tab removes it.
static ui_widget *tabs_strip, *tabs_pages[3], *tabs_status;

static void tabs_show_page(void)
{
    int sel = ui_tabs_selected(tabs_strip);
    for (int i = 0; i < 3; i++)
        ui_widget_show(tabs_pages[i], i == sel);
}

static void tabs_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    tabs_show_page();
    char s[40];
    snprintf(s, sizeof s, "Selected: %d", ui_tabs_selected(tabs_strip));
    ui_widget_set_text(tabs_status, s);
}

static void tabs_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)user;
    ui_tabs_remove(w, *(int *)arg);
    tabs_show_page();
}

static void tabs_many(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    for (int i = 0; i < 12; i++) {
        char s[24];
        snprintf(s, sizeof s, "Extra tab %d", i + 1);
        int k = ui_tabs_add(tabs_strip, s, 100 + i);
        if (k >= 0)
            ui_tabs_set_closable(tabs_strip, k, true);
    }
}

static void tabs_window(void)
{
    ui_window *win = ui_window_new("Tabs", 340, 160, 0);
    if (win == NULL)
        return;
    int th = ui_tabs_height(0);
    tabs_strip = ui_tabs_new(win, 10, 10, 320);
    static const char *const names[3] = { "First", "Second", "A third, longer tab" };
    for (int i = 0; i < 3; i++) {
        ui_tabs_add(tabs_strip, names[i], i);
        char s[40];
        snprintf(s, sizeof s, "Page %d", i + 1);
        tabs_pages[i] = ui_label_new(win, 20, 10 + th + 14, 200, 18, s);
        ui_widget_show(tabs_pages[i], i == 0);
    }
    ui_tabs_set_modified(tabs_strip, 1, true);
    ui_tabs_set_closable(tabs_strip, 1, true);
    ui_on(tabs_strip, UI_CHANGED, tabs_changed, NULL);
    ui_on(tabs_strip, UI_TAB_CLOSE, tabs_close, NULL);
    tabs_status = ui_label_new(win, 10, 100, 200, 18, "Selected: 0");
    ui_widget *many = ui_button_new(win, 10, 124, 70, 24, "Many");
    ui_on(many, UI_CLICKED, tabs_many, NULL);
}

// "Slider" window (11.9a): three sliders, each with a label showing its value.
static void slider_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)arg;
    if (event != UI_CHANGED)
        return;
    char s[16];
    snprintf(s, sizeof s, "%d", ui_slider_value(w));
    ui_widget_set_text(user, s);
}

static void slider_window(void)
{
    static const struct { int min, max; } ranges[3] = { { 0, 100 }, { 0, 10 }, { -50, 50 } };
    ui_window *win = ui_window_new("Slider", 280, 130, 0);
    if (win == NULL)
        return;
    for (int i = 0; i < 3; i++) {
        int y = 10 + i * 36;
        ui_widget *val = ui_label_new(win, 220, y + 2, 50, 0, "");
        ui_widget *sl = ui_slider_new(win, 10, y, 200, 24);
        if (sl == NULL || val == NULL)
            continue;
        ui_slider_set_range(sl, ranges[i].min, ranges[i].max);
        ui_slider_set(sl, ranges[i].min);
        char s[16];
        snprintf(s, sizeof s, "%d", ranges[i].min);
        ui_widget_set_text(val, s);
        ui_on(sl, UI_CHANGED, slider_changed, val);
    }
}

// The demo's windows, in the order they open. `uidemo NAME...` opens only
// the named ones (one at a time, for a screenshot of a single window).
static const struct {
    const char *name;
    void (*open)(void);
} windows[] = {
    {"counters", counters_window},
    {"buttons", buttons_window},
    {"choices", choices_window},
    {"fields", fields_window},
    {"scrollbars", scroll_window},
    {"lists", list_window},
    {"dropdowns", dropdown_window},
    {"menus", context_window},
    {"group", group_window},
    {"areas", area_window},
    {"dialogs", dialogs_window},
    {"tree", tree_window},
    {"markdown", markdown_window},
    {"html", html_window},
    {"hex", hex_window},
    {"code", code_window},
    {"split", split_window},
    {"tabs", tabs_window},
    {"slider", slider_window},
};
#define NWINDOWS (sizeof windows / sizeof windows[0])

static int find_window(const char *name)
{
    for (size_t i = 0; i < NWINDOWS; i++)
        if (strcmp(windows[i].name, name) == 0)
            return (int)i;
    return -1;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (find_window(argv[i]) < 0) {
            fprintf(stderr, "uidemo: no window '%s'; the windows are:", argv[i]);
            for (size_t j = 0; j < NWINDOWS; j++)
                fprintf(stderr, " %s", windows[j].name);
            fputc('\n', stderr);
            return 1;
        }
    }
    if (ui_init() < 0) {
        perror("uidemo: ui_init");
        return 1;
    }
    if (argc < 2) {
        for (size_t i = 0; i < NWINDOWS; i++)
            windows[i].open();
    } else {
        for (int i = 1; i < argc; i++)
            windows[find_window(argv[i])].open();
    }
    int r = ui_run();
    if (r < 0)
        perror("uidemo");
    ui_exit();
    return r < 0;
}
