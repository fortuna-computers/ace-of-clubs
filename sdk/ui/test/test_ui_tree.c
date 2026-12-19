// Host tests for the tree view widget (sdk/ui/ui_tree.c, task 9.2.17b)
// against the fake window manager. Run with `make test` in kernel/.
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

#define HID_ENTER 0x28
#define HID_TAB 0x2B
#define HID_HOME 0x4A
#define HID_PGUP 0x4B
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_MINUS 0x56
#define HID_KP_PLUS 0x57
#define HID_MENU 0x65

static int changes, activates, expands, collapses, clicks, contexts;
static ui_tree_node *last_node;
static int ctx_x, ctx_y;
// What the UI_EXPAND/UI_COLLAPSE callbacks do.
static enum { CB_NONE, CB_ADD3, CB_REMOVE_SELF, CB_REMOVE_KIDS } on_expand, on_collapse;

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

static void act(ui_widget *t, ui_tree_node *n, int what)
{
    if (what == CB_ADD3) {
        for (int i = 0; i < 3; i++)
            assert(ui_tree_add(t, n, "kid", i) != NULL);
    } else if (what == CB_REMOVE_SELF) {
        assert(ui_tree_remove(t, n) == 0);
    } else if (what == CB_REMOVE_KIDS) {
        assert(ui_tree_remove_children(t, n) == 0);
    }
}

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    switch (event) {
    case UI_CHANGED: changes++; break;
    case UI_ACTIVATE: activates++; break;
    case UI_CLICKED: clicks++; break;
    case UI_EXPAND:
        expands++;
        last_node = arg;
        act(w, arg, on_expand);
        break;
    case UI_COLLAPSE:
        collapses++;
        last_node = arg;
        act(w, arg, on_collapse);
        break;
    case UI_CONTEXT: {
        ui_context *c = arg;
        contexts++;
        ctx_x = c->x;
        ctx_y = c->y;
        break;
    }
    }
}

static void key(int hid)
{
    fake_key(1, hid, 0, 0, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, 0, false);
    assert(ui_dispatch() == 0);
}

// Row height 16 (a 14 px font + 2); the tree is at (10, 10); rows start 2 px
// down; level d's box column is window x 12 + 16 (d + 1) (16 wide; column 0 is for the lines), its text after it.
#define ROW_Y(k) (10 + 2 + 16 * (k) + 8)
#define BOX_X(d) (12 + 16 * ((d) + 1) + 8)
#define TEXT_X(d) (12 + 16 * ((d) + 2) + 20)

static void press(int button, int x, int row)
{
    fake_press(1, button, x, ROW_Y(row), true);
    assert(ui_dispatch() == 0);
    fake_press(1, button, x, ROW_Y(row), false);
    assert(ui_dispatch() == 0);
}

static void dclick(int x, int row)
{
    fake_press_double(1, UI_BUTTON_LEFT, x, ROW_Y(row));
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, x, ROW_Y(row), false);
    assert(ui_dispatch() == 0);
}

static void reset_counts(void)
{
    changes = activates = expands = collapses = clicks = contexts = 0;
    last_node = NULL;
    on_expand = on_collapse = CB_NONE;
}

// A window with a tree at (10, 10), 150 wide, `vis` rows high, focused, with
// every event counted.
static ui_widget *setup(int vis)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("T", 300, 250, 0);
    ui_widget *t = ui_tree_new(win, 10, 10, 150, 4 + 16 * vis);
    assert(t != NULL);
    int evs[] = { UI_CHANGED, UI_ACTIVATE, UI_EXPAND, UI_COLLAPSE, UI_CONTEXT };
    for (size_t i = 0; i < sizeof evs / sizeof *evs; i++)
        assert(ui_on(t, evs[i], on_event, NULL) == 0);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(t) == 0);
    reset_counts();
    return t;
}

// The visible rows' texts joined by ",", e.g. "A,B,B1".
static void rows_are(ui_widget *w, const char *want)
{
    ui_tree_store *s = ui_widget_data(w);   // the store is the state's first member
    char got[512] = "";
    int n = ui__tree_rows(s);
    for (int i = 0; i < n; i++) {
        if (i > 0)
            strcat(got, ",");
        strcat(got, s->rows[i]->text);
    }
    if (strcmp(got, want) != 0)
        fprintf(stderr, "rows: got \"%s\", want \"%s\"\n", got, want);
    assert(strcmp(got, want) == 0);
}

static ui_widget *bar_of(ui_widget *t)
{
    return t->first;
}

static int top_of(ui_widget *t)
{
    return ui_scroll_value(bar_of(t));
}

// A, B (B1, B2 (B2a)), C; nothing open.
static ui_tree_node *A, *B, *B1, *B2, *B2a, *C;
static void fill(ui_widget *t)
{
    A = ui_tree_add(t, NULL, "A", 1);
    B = ui_tree_add(t, NULL, "B", 2);
    C = ui_tree_add(t, NULL, "C", 3);
    B1 = ui_tree_add(t, B, "B1", 21);
    B2 = ui_tree_add(t, B, "B2", 22);
    B2a = ui_tree_add(t, B2, "B2a", 221);
    assert(A && B && C && B1 && B2 && B2a);
}

static void test_api(void)
{
    ui_widget *t = setup(8);
    fill(t);
    rows_are(t, "A,B,C");
    assert(ui_tree_child_count(t, NULL) == 3 && ui_tree_child_count(t, B) == 2);
    assert(ui_tree_child(t, NULL, 1) == B && ui_tree_child(t, B, 1) == B2);
    assert(ui_tree_parent(t, B1) == B && ui_tree_parent(t, A) == NULL);
    assert(strcmp(ui_tree_text(t, B2a), "B2a") == 0 && ui_tree_data(t, B2) == 22);
    ui_tree_node *b0 = ui_tree_insert(t, B, 0, "B0", 20);
    assert(b0 != NULL && ui_tree_child(t, B, 0) == b0 && ui_tree_child_count(t, B) == 3);
    char buf[8] = "new";
    assert(ui_tree_set_text(t, b0, buf) == 0 && ui_tree_set_data(t, b0, 7) == 0);
    buf[0] = 'X';   // a copy is kept
    assert(strcmp(ui_tree_text(t, b0), "new") == 0 && ui_tree_data(t, b0) == 7);
    assert(ui_tree_remove(t, b0) == 0 && ui_tree_child_count(t, B) == 2);
    assert(ui_tree_expand(t, B, true) == 0 && ui_tree_is_expanded(t, B));
    rows_are(t, "A,B,B1,B2,C");
    assert(ui_tree_expand(t, B2, true) == 0);
    rows_are(t, "A,B,B1,B2,B2a,C");
    assert(changes == 0 && expands == 0);   // program calls: silent

    // Errors: EINVAL, logged; nothing changes.
    ui_widget *other = ui_tree_new(t->parent, 170, 10, 100, 100);
    ui_tree_node *foreign = ui_tree_add(other, NULL, "x", 0);
    ui_widget *btn = ui_button_new(t->parent, 170, 150, 0, 0, "b");
    quiet(true);
    errno = 0;
    assert(ui_tree_text(t, foreign) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tree_add(t, foreign, "y", 0) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tree_remove(t, NULL) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tree_select(t, foreign) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tree_child(t, B, 2) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tree_insert(t, B, 5, "z", 0) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tree_add(t, B, "\xC3", 0) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tree_child_count(NULL, NULL) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tree_selected(btn) == NULL && errno == EINVAL);
    quiet(false);
    rows_are(t, "A,B,B1,B2,B2a,C");
    assert(ui_tree_child_count(other, NULL) == 1);

    // remove_children(NULL) clears.
    assert(ui_tree_select(t, B2a) == 0);
    assert(ui_tree_remove_children(t, NULL) == 0);
    rows_are(t, "");
    assert(ui_tree_selected(t) == NULL && ui_tree_child_count(t, NULL) == 0);
    ui_exit();
}

static void test_mouse(void)
{
    ui_widget *t = setup(4);
    fill(t);
    ui_widget *bar = bar_of(t);
    assert(!ui_widget_visible(bar));
    // The box opens B: rows below shift down, the bar appears (5 rows > 4).
    press(UI_BUTTON_LEFT, BOX_X(0), 1);
    rows_are(t, "A,B,B1,B2,C");
    assert(ui_widget_visible(bar) && ui_tree_selected(t) == NULL && changes == 0);
    assert(ui_widget_has_focus(t));
    // A row: selects (B2 at depth 1, row 3), also on its indent left of the box column.
    press(UI_BUTTON_LEFT, TEXT_X(1), 3);
    assert(ui_tree_selected(t) == B2 && changes == 1);
    press(UI_BUTTON_LEFT, TEXT_X(1), 3);   // the same: no event
    assert(changes == 1);
    press(UI_BUTTON_LEFT, BOX_X(1), 2);   // level 1's box column, B1 has no box: selects
    assert(ui_tree_selected(t) == B1 && changes == 2);
    // B2's box (level 1) opens it.
    press(UI_BUTTON_LEFT, BOX_X(1), 3);
    rows_are(t, "A,B,B1,B2,B2a,C");
    assert(ui_tree_selected(t) == B1 && changes == 2);
    // Below the last row (scrolled to the end): nothing.
    assert(ui_tree_show(t, C) == 0 && top_of(t) == 2);
    // The wheel scrolls without selecting.
    assert(ui_dispatch() == 0);
    fake_clear();
    fake_press(1, FC_BUTTON_WHEEL_UP, TEXT_X(0), ROW_Y(1), true);
    assert(ui_dispatch() == 0);
    assert(top_of(t) == 0 && ui_tree_selected(t) == B1);
    assert(fake_count("scroll 0,-") == 1);   // 16.28e: scrolled up by two rows
    // Closing B (its box) with B1 selected inside: B is selected, one UI_CHANGED,
    // then UI_COLLAPSE.
    press(UI_BUTTON_LEFT, BOX_X(0), 1);
    rows_are(t, "A,B,C");
    assert(ui_tree_selected(t) == B && changes == 3 && collapses == 1 && last_node == B);
    assert(!ui_widget_visible(bar));
    // Below the rows: nothing.
    press(UI_BUTTON_LEFT, TEXT_X(0), 3);
    assert(ui_tree_selected(t) == B && changes == 3);
    // B2 kept its state: B opens with B2 open.
    press(UI_BUTTON_LEFT, BOX_X(0), 1);
    rows_are(t, "A,B,B1,B2,B2a,C");
    ui_exit();
}

static void test_lazy(void)
{
    ui_widget *t = setup(8);
    fill(t);
    assert(ui_tree_set_expandable(t, A, true) == 0);
    // Fills 3 kids in UI_EXPAND: they show.
    on_expand = CB_ADD3;
    press(UI_BUTTON_LEFT, BOX_X(0), 0);
    assert(expands == 1 && last_node == A && ui_tree_is_expanded(t, A));
    rows_are(t, "A,kid,kid,kid,B,C");
    // Opening again with kids: no UI_EXPAND.
    press(UI_BUTTON_LEFT, BOX_X(0), 0);   // close
    press(UI_BUTTON_LEFT, BOX_X(0), 0);   // open
    assert(expands == 1 && collapses == 1);
    rows_are(t, "A,kid,kid,kid,B,C");
    // UI_COLLAPSE removes the kids: A stays expandable, so its box stays and
    // the next open asks again.
    on_collapse = CB_REMOVE_KIDS;
    press(UI_BUTTON_LEFT, BOX_X(0), 0);
    rows_are(t, "A,B,C");
    assert(ui_tree_child_count(t, A) == 0 && collapses == 2);
    on_expand = CB_ADD3;
    press(UI_BUTTON_LEFT, BOX_X(0), 0);
    assert(expands == 2);
    rows_are(t, "A,kid,kid,kid,B,C");
    // Collapse callback removing the kids of a node that isn't expandable:
    // the box goes (a click there selects instead).
    on_collapse = CB_REMOVE_KIDS;
    assert(ui_tree_expand(t, B, true) == 0);
    press(UI_BUTTON_LEFT, BOX_X(0), 4);   // B's box
    rows_are(t, "A,kid,kid,kid,B,C");
    assert(ui_tree_child_count(t, B) == 0);
    press(UI_BUTTON_LEFT, BOX_X(0), 4);
    assert(ui_tree_selected(t) == B && expands == 2);
    // Expandable, the callback adds none: a leaf, not opened.
    ui_tree_node *empty = ui_tree_add(t, NULL, "empty", 0);
    ui_tree_set_expandable(t, empty, true);
    on_expand = CB_NONE;
    press(UI_BUTTON_LEFT, BOX_X(0), 6);
    assert(expands == 3 && !ui_tree_is_expanded(t, empty));
    assert(ui_tree_selected(t) == B);
    press(UI_BUTTON_LEFT, BOX_X(0), 6);   // no box now: selects
    assert(expands == 3 && ui_tree_selected(t) == empty);
    // The callback removes the node itself: no crash, rows right.
    ui_tree_node *gone = ui_tree_add(t, NULL, "gone", 0);
    ui_tree_set_expandable(t, gone, true);
    on_expand = CB_REMOVE_SELF;
    press(UI_BUTTON_LEFT, BOX_X(0), 7);
    assert(expands == 4);
    rows_are(t, "A,kid,kid,kid,B,C,empty");
    // ... also from the program's ui_tree_expand (which emits UI_EXPAND).
    gone = ui_tree_add(t, NULL, "gone", 0);
    ui_tree_set_expandable(t, gone, true);
    assert(ui_tree_expand(t, gone, true) == 0 && expands == 5);
    rows_are(t, "A,kid,kid,kid,B,C,empty");
    ui_exit();
}

static void test_keys(void)
{
    ui_widget *t = setup(4);
    fill(t);
    key(HID_DOWN);   // none selected: the first row
    assert(ui_tree_selected(t) == A && changes == 1);
    key(HID_UP);     // at the top: stays
    assert(ui_tree_selected(t) == A && changes == 1);
    key(HID_DOWN);
    assert(ui_tree_selected(t) == B);
    key(HID_RIGHT);  // opens
    rows_are(t, "A,B,B1,B2,C");
    assert(ui_tree_selected(t) == B && changes == 2);
    key(HID_RIGHT);  // goes to the first child
    assert(ui_tree_selected(t) == B1 && changes == 3);
    key(HID_RIGHT);  // a leaf: nothing
    assert(ui_tree_selected(t) == B1 && changes == 3);
    key(HID_END);    // scrolls
    assert(ui_tree_selected(t) == C && top_of(t) == 1);
    key(HID_HOME);
    assert(ui_tree_selected(t) == A && top_of(t) == 0);
    key(HID_PGDN);   // 3 rows (a page of 4, less one)
    assert(ui_tree_selected(t) == B2);
    key(HID_PGDN);
    assert(ui_tree_selected(t) == C);
    key(HID_PGUP);
    assert(ui_tree_selected(t) == B);
    key(HID_DOWN);
    key(HID_DOWN);
    assert(ui_tree_selected(t) == B2);
    key(HID_KP_PLUS);
    rows_are(t, "A,B,B1,B2,B2a,C");
    key(HID_KP_MINUS);
    rows_are(t, "A,B,B1,B2,C");
    key(HID_LEFT);   // closed: to the parent
    assert(ui_tree_selected(t) == B);
    int c = collapses;
    key(HID_LEFT);   // open: closes
    rows_are(t, "A,B,C");
    assert(ui_tree_selected(t) == B && collapses == c + 1);
    key(HID_LEFT);   // top level, closed: nothing
    assert(ui_tree_selected(t) == B);
    // Enter: UI_ACTIVATE; with no callback, the default button.
    key(HID_ENTER);
    assert(activates == 1);
    ui_widget *def = ui_button_new(t->parent, 170, 10, 0, 0, "OK");
    assert(ui_on(def, UI_CLICKED, on_event, NULL) == 0);
    assert(ui_window_set_default(t->parent, def) == 0);
    ui_on(t, UI_ACTIVATE, NULL, NULL);
    key(HID_ENTER);
    assert(activates == 1 && clicks == 1);
    // Up with none selected: the last row.
    ui_tree_select(t, NULL);
    key(HID_UP);
    assert(ui_tree_selected(t) == C);
    key(HID_TAB);    // Tab bubbles
    assert(!ui_widget_has_focus(t));
    ui_exit();
}

static void test_double_click(void)
{
    ui_widget *t = setup(8);
    fill(t);
    // On a branch's row: selects, toggles, activates.
    press(UI_BUTTON_LEFT, TEXT_X(0), 1);
    dclick(TEXT_X(0), 1);
    rows_are(t, "A,B,B1,B2,C");
    assert(ui_tree_selected(t) == B && activates == 1);
    dclick(TEXT_X(0), 1);
    rows_are(t, "A,B,C");
    assert(activates == 2);
    // On a leaf: only activates.
    press(UI_BUTTON_LEFT, TEXT_X(0), 0);
    dclick(TEXT_X(0), 0);
    rows_are(t, "A,B,C");
    assert(ui_tree_selected(t) == A && activates == 3);
    // On the box: two toggles in all, no activate.
    press(UI_BUTTON_LEFT, BOX_X(0), 1);
    dclick(BOX_X(0), 1);
    rows_are(t, "A,B,C");
    assert(activates == 3 && ui_tree_selected(t) == A);
    ui_exit();
}

static void test_program_select_remove(void)
{
    ui_widget *t = setup(8);
    fill(t);
    // Selecting a hidden node: selected, nothing opened.
    assert(ui_tree_select(t, B2a) == 0 && ui_tree_selected(t) == B2a);
    rows_are(t, "A,B,C");
    // Remove: next sibling, else previous, else parent, else none; silent.
    ui_tree_expand(t, B, true);
    assert(ui_tree_select(t, B1) == 0);
    assert(ui_tree_remove(t, B1) == 0 && ui_tree_selected(t) == B2);
    assert(ui_tree_remove(t, B2a) == 0);   // not the selection's: stays
    assert(ui_tree_selected(t) == B2);
    ui_tree_node *b3 = ui_tree_add(t, B, "B3", 0);
    assert(ui_tree_select(t, b3) == 0 && ui_tree_remove(t, b3) == 0 && ui_tree_selected(t) == B2);
    assert(ui_tree_remove(t, B2) == 0 && ui_tree_selected(t) == B);
    // Removing an ancestor of the selection.
    B1 = ui_tree_add(t, B, "B1", 0);
    ui_tree_select(t, B1);
    assert(ui_tree_remove(t, B) == 0 && ui_tree_selected(t) == C);
    assert(ui_tree_remove(t, C) == 0 && ui_tree_selected(t) == A);
    assert(ui_tree_remove(t, A) == 0 && ui_tree_selected(t) == NULL);
    // remove_children moves a selection inside to the node; closing by the
    // program too.
    fill(t);
    ui_tree_expand(t, B, true);
    ui_tree_select(t, B1);
    assert(ui_tree_expand(t, B, false) == 0 && ui_tree_selected(t) == B);
    ui_tree_select(t, B2a);
    assert(ui_tree_remove_children(t, B) == 0 && ui_tree_selected(t) == B);
    assert(changes == 0 && collapses == 0 && expands == 0);
    ui_exit();
}

static void test_show_and_scroll(void)
{
    ui_widget *t = setup(3);
    ui_tree_node *p = NULL;
    for (int i = 0; i < 5; i++)
        assert(ui_tree_add(t, NULL, "top", i) != NULL);
    for (int d = 0; d < 4; d++)
        p = ui_tree_add(t, p, "deep", d);   // under "top"s: a chain after them
    rows_are(t, "top,top,top,top,top,deep");
    assert(ui_tree_show(t, p) == 0 && expands == 0);
    rows_are(t, "top,top,top,top,top,deep,deep,deep,deep");
    assert(top_of(t) == 6 && ui_tree_selected(t) == NULL);
    // The scrollbar's position is the tree's: the first visible row's text is drawn.
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    assert(fake_count("\"deep\"") == 3 && fake_count("\"top\"") == 0);
    ui_exit();
}

static void test_context_and_paint(void)
{
    ui_widget *t = setup(8);
    fill(t);
    ui_tree_expand(t, B, true);
    // A right press selects the row, then the context event.
    press(UI_BUTTON_RIGHT, TEXT_X(1), 3);
    assert(ui_tree_selected(t) == B2 && changes == 1 && contexts == 1);
    // Keyboard: under the selected row's text (row 3, depth 1).
    fake_key(1, HID_MENU, 0, 0, true);
    assert(ui_dispatch() == 0);
    assert(contexts == 2 && ctx_x == 2 + 48 && ctx_y == 2 + 4 * 16);
    // Paint: boxes for B (open: no vertical bar) and B2 (closed), the
    // highlight from the text's x.
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    assert(fake_count("rect 31,31 9x9") == 2);    // B's box at level 0, row 1
    assert(fake_count("rect 47,63 9x9") == 2);    // B2's at level 1, row 3
    assert(fake_count("line 51,65 51,69") == 1);  // B2's vertical bar: closed
    assert(fake_count("line 35,33 35,37") == 0);  // none for B: open
    assert(fake_count("rect 60,60 98x16 c") == 1);   // the highlight
    assert(fake_count("\"B2\"") == 1);
    ui_exit();
}

static void test_disabled(void)
{
    ui_widget *t = setup(8);
    fill(t);
    assert(ui_widget_enable(t, false) == 0);
    press(UI_BUTTON_LEFT, BOX_X(0), 1);
    press(UI_BUTTON_LEFT, TEXT_X(0), 0);
    key(HID_DOWN);
    rows_are(t, "A,B,C");
    assert(changes == 0 && ui_tree_selected(t) == NULL);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0 && fake_count("rect") >= 1);
    ui_exit();
}


// The dot counts of the "dotline" commands of one paint, joined by ",": the
// card puts a dot on every even coordinate between the endpoints (window
// coordinates).
static void dots_are(const char *want)
{
    char got[256] = "";
    const char *p = fake_log();
    while ((p = strstr(p, "\ndotline ")) != NULL) {
        int x1, y1, x2, y2;
        p += 9;
        if (sscanf(p, "%d,%d %d,%d", &x1, &y1, &x2, &y2) != 4)
            break;
        int a = x1 == x2 ? y1 : x1, b = x1 == x2 ? y2 : x2;
        if (a > b) {
            int t = a;
            a = b;
            b = t;
        }
        int n = 0;
        for (int c = a; c <= b; c++)
            n += (c & 1) == 0;
        char num[16];
        snprintf(num, sizeof num, "%s%d", got[0] != '\0' ? "," : "", n);
        strcat(got, num);
    }
    if (strcmp(got, want) != 0)
        fprintf(stderr, "dots: got \"%s\", want \"%s\"\n", got, want);
    assert(strcmp(got, want) == 0);
}

// Dotted lines (9.2.17c). A, B (B1, B2 (B2a)), C open; each row's lines are
// its own vertical (to the middle, or the whole row when a sibling follows),
// the ancestors' continuing verticals, and the horizontal (shorter to a box).
static void test_lines(void)
{
    ui_widget *t = setup(8);
    fill(t);
    ui_tree_expand(t, B, true);
    ui_tree_expand(t, B2, true);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    dots_are("8,12,"        // A: vertical, horizontal to the text
             "8,6,"         // B: vertical, horizontal to its box
             "8,8,12,"      // B1: B's line goes on, own vertical, horizontal
             "8,5,6,"       // B2: B's line, own (last child: to the middle), box
             "8,5,12,"      // B2a: B's line (B2 is last: none), own, horizontal
             "5,12");       // C: the last top-level node
    ui_exit();
}

// Icons (9.2.17c).
static void test_icons(void)
{
    ui_widget *t = setup(3);   // 52 px high
    fill(t);
    quiet(true);
    assert(ui_tree_set_icon_size(t, 16, 0) < 0 && errno == EINVAL);
    assert(ui_tree_set_icon_size(t, 65, 65) < 0 && errno == EINVAL);
    assert(ui_tree_set_icon_size(t, -1, -1) < 0 && errno == EINVAL);
    assert(ui_tree_set_icon(t, A, 1024) < 0 && errno == EINVAL);
    assert(ui_tree_set_icon(t, A, -2) < 0 && errno == EINVAL);
    quiet(false);
    assert(ui_tree_set_icon_size(t, 16, 16) == 0);
    assert(ui_tree_set_icon(t, A, 7) == 0);
    assert(ui_tree_set_icon(t, B, -1) == 0);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    // Rows are 18 high now (16 + 2): 2 of the 3 fit; the icon is at the text's
    // x (window 46), centered (y 10 + 2 + 1); the text 19 px further.
    assert(fake_count("image") == 1);
    assert(fake_count("image 46,13 s7") == 1);
    assert(fake_count("text 65,14 f0 c") == 1 && fake_count("\"A\"") == 1);
    assert(fake_count("text 65,32 f0 c") == 1 && fake_count("\"B\"") == 1);   // no icon: same x
    assert(fake_count("\"C\"") == 0);
    // Back to no icons: rows of 16, text at the old x, no image.
    assert(ui_tree_set_icon_size(t, 0, 0) == 0);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    assert(fake_count("image") == 0 && fake_count("text 46,13 f0 c") == 1);
    assert(fake_count("\"C\"") == 1);
    ui_exit();
}

int main(void)
{
    test_api();
    test_mouse();
    test_lazy();
    test_keys();
    test_double_click();
    test_program_select_remove();
    test_show_and_scroll();
    test_context_and_paint();
    test_disabled();
    test_lines();
    test_icons();
    printf("test_ui_tree: all passed\n");
    return 0;
}
