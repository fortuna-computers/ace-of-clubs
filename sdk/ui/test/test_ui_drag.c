// Host tests for drag and drop (sdk/ui, task 9.9a): the list box as source
// and target, over the fake window manager. Run with `make test` in kernel/.
#include <assert.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_ESC 0x29

// Row height 16; list A at (10, 10), list B at (150, 10), both 120 wide.
#define AX 40
#define BX 180
#define ROW_Y(k) (10 + 2 + 16 * (k) + 8)

static char log_[512];
static bool accept = true;
static ui_drop_effect answer = UI_DROP_COPY;   // what B's OVER says
static int a_activates, a_changes;
static unsigned last_mods;
static int last_x, last_y;
static ui_widget *A, *B;

static void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    size_t n = strlen(log_);
    vsnprintf(log_ + n, sizeof log_ - n, fmt, ap);
    va_end(ap);
}

static void expect(const char *want)
{
    if (strcmp(log_, want) != 0)
        fprintf(stderr, "log: \"%s\", want \"%s\"\n", log_, want);
    assert(strcmp(log_, want) == 0);
    log_[0] = '\0';
}

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    const char *n = w == A ? "A" : "B";
    ui_drag *d = arg;
    switch (event) {
    case UI_DRAG_BEGIN:
        d->accept = accept;
        note("%s:begin ", n);
        break;
    case UI_DRAG_OVER:
        d->effect = w == B ? answer : UI_DROP_NONE;
        last_mods = d->mods;
        last_x = d->x;
        last_y = d->y;
        note("%s:over(%d,%d) ", n, d->x, d->y);
        break;
    case UI_DROP:
        note("%s:drop%d ", n, d->effect);
        break;
    case UI_DRAG_END:
        note("%s:end%d ", n, d->effect);
        break;
    case UI_CHANGED:
        a_changes++;
        break;
    case UI_ACTIVATE:
        a_activates++;
        break;
    }
}

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

static void pump(void)
{
    assert(ui_dispatch() == 0);
}

static void down(int x, int y, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, x, y, true, mods);
    pump();
}

static void up(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    pump();
}

static void move(int x, int y, unsigned mods)
{
    fake_move_mods(1, x, y, 1, mods);
    pump();
}

static void sel_is(ui_widget *l, const char *want)   // digits of the selected rows
{
    char got[32] = "";
    for (int i = 0; i < ui_list_count(l); i++) {
        if (ui_list_is_selected(l, i))
            strcat(got, (char[]){ (char)('0' + i), 0 });
    }
    if (strcmp(got, want) != 0)
        fprintf(stderr, "selected \"%s\", want \"%s\"\n", got, want);
    assert(strcmp(got, want) == 0);
}

// A window with two lists: A (rows 0..rows-1, multi) and B (3 rows).
static void setup(int rows, bool a_handlers)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("D", 300, 250, 0);
    A = ui_list_new(win, 10, 10, 120, 4 + 16 * 5, UI_LIST_MULTI);
    B = ui_list_new(win, 150, 10, 120, 4 + 16 * 5, 0);
    assert(A != NULL && B != NULL);
    for (int i = 0; i < rows; i++) {
        char s[16];
        snprintf(s, sizeof s, "row %d", i);
        assert(ui_list_add(A, s, i) == i);
    }
    for (int i = 0; i < 3; i++)
        assert(ui_list_add(B, "b", i) == i);
    if (a_handlers) {
        assert(ui_on(A, UI_DRAG_BEGIN, on_event, NULL) == 0);
        assert(ui_on(A, UI_DRAG_OVER, on_event, NULL) == 0);
        assert(ui_on(A, UI_DRAG_END, on_event, NULL) == 0);
    }
    assert(ui_on(A, UI_CHANGED, on_event, NULL) == 0);
    assert(ui_on(A, UI_ACTIVATE, on_event, NULL) == 0);
    assert(ui_on(B, UI_DRAG_OVER, on_event, NULL) == 0);
    assert(ui_on(B, UI_DROP, on_event, NULL) == 0);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    pump();
    accept = true;
    answer = UI_DROP_COPY;
    log_[0] = '\0';
    a_activates = a_changes = 0;
    ui_list_select(A, 1, true);
    ui_list_select(A, 2, true);
}

static void test_threshold(void)
{
    setup(6, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 3, ROW_Y(1), 0);
    expect("");
    move(AX, ROW_Y(1) - 3, 0);
    expect("");
    sel_is(A, "12");   // the press didn't touch the selection yet
    move(AX + 4, ROW_Y(1), 0);
    expect("A:begin A:over(34,26) ");
    up(AX + 4, ROW_Y(1));
    expect("A:over(34,26) A:end0 ");   // over A itself: its OVER said NONE
    sel_is(A, "12");
    ui_exit();
}

static void test_no_drag_cases(void)
{
    // No callback: the old behavior, the press selects at once.
    setup(6, false);
    down(AX, ROW_Y(1), 0);
    sel_is(A, "1");
    move(AX + 20, ROW_Y(1), 0);
    up(AX, ROW_Y(1));
    expect("");
    ui_exit();
    // A callback that doesn't accept: the press selects when the drag is refused.
    setup(6, true);
    accept = false;
    ui_list_select_none(A);
    ui_list_select(A, 1, true);
    ui_list_select(A, 2, true);
    down(AX, ROW_Y(2), 0);
    move(AX + 5, ROW_Y(2), 0);
    expect("A:begin ");
    sel_is(A, "2");
    move(AX + 5, ROW_Y(4), 0);   // and the drag extends the selection as ever
    sel_is(A, "234");
    up(AX + 5, ROW_Y(4));
    expect("");
    ui_exit();
    // An unselected row: no BEGIN.
    setup(6, true);
    down(AX, ROW_Y(4), 0);
    move(AX + 10, ROW_Y(4), 0);
    expect("");
    up(AX + 10, ROW_Y(4));
    ui_exit();
    // Ctrl or Shift on a selected row: no BEGIN.
    setup(6, true);
    down(AX, ROW_Y(1), UI_MOD_CTRL);
    move(AX + 10, ROW_Y(1), UI_MOD_CTRL);
    expect("");
    up(AX + 10, ROW_Y(1));
    ui_exit();
    setup(6, true);
    down(AX, ROW_Y(1), UI_MOD_SHIFT);
    move(AX + 10, ROW_Y(1), UI_MOD_SHIFT);
    expect("");
    up(AX + 10, ROW_Y(1));
    ui_exit();
}

static void test_drop(void)
{
    setup(6, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 10, ROW_Y(1), 0);
    expect("A:begin A:over(40,26) ");
    move(BX, ROW_Y(0), UI_MOD_CTRL);
    expect("B:over(30,10) ");
    assert(last_mods == UI_MOD_CTRL && last_x == 30 && last_y == 10);
    move(BX + 1, ROW_Y(1), 0);
    expect("B:over(31,26) ");
    up(BX + 1, ROW_Y(1));
    expect("B:over(31,26) B:drop1 A:end1 ");
    sel_is(A, "12");
    // The same, with MOVE.
    answer = UI_DROP_MOVE;
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    log_[0] = '\0';
    move(BX, ROW_Y(1), 0);
    up(BX, ROW_Y(1));
    expect("B:over(30,26) B:over(30,26) B:drop2 A:end2 ");
    // Released over a widget whose OVER left NONE: no DROP.
    answer = UI_DROP_NONE;
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    log_[0] = '\0';
    move(BX, ROW_Y(1), 0);
    up(BX, ROW_Y(1));
    expect("B:over(30,26) B:over(30,26) A:end0 ");
    // Released over nothing (no handler there).
    answer = UI_DROP_COPY;
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    log_[0] = '\0';
    move(140, 200, 0);
    up(140, 200);
    expect("A:end0 ");
    ui_exit();
}

static void test_cancel(void)
{
    setup(6, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    move(BX, ROW_Y(1), 0);
    log_[0] = '\0';
    fake_key(1, HID_ESC, 0, 0, true);
    pump();
    expect("A:end0 ");
    move(BX, ROW_Y(2), 0);
    move(AX, ROW_Y(3), 0);
    up(AX, ROW_Y(3));
    expect("");
    sel_is(A, "12");   // the rest of the gesture did nothing
    // A new gesture works.
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    expect("A:begin A:over(35,26) ");
    ui_exit();
}

static void test_release_without_move(void)
{
    setup(6, true);
    down(AX, ROW_Y(2), 0);
    sel_is(A, "12");
    up(AX, ROW_Y(2));
    sel_is(A, "2");
    assert(a_changes == 1);
    expect("");
    ui_exit();
}

// Review 16.10 §5.5: a source hidden or disabled mid-drag gets UI_DRAG_END
// (effect NONE); the rest of the gesture does nothing.
static void test_source_hidden(void)
{
    for (int disable = 0; disable < 2; disable++) {
        setup(6, true);
        down(AX, ROW_Y(1), 0);
        move(AX + 5, ROW_Y(1), 0);
        move(BX, ROW_Y(1), 0);
        log_[0] = '\0';
        if (disable)
            assert(ui_widget_enable(A, false) == 0);
        else
            assert(ui_widget_show(A, false) == 0);
        expect("A:end0 ");
        move(BX, ROW_Y(2), 0);
        up(BX, ROW_Y(2));
        expect("");
        ui_exit();
    }
}

// Review 16.10 §5.10: a row inserted above the pressed row while the press
// waits keeps the click on the row that was pressed.
static void test_insert_while_pending(void)
{
    setup(6, true);
    down(AX, ROW_Y(2), 0);
    assert(ui_list_insert(A, 0, "new", 99) == 0);
    up(AX, ROW_Y(2));
    sel_is(A, "3");   // the old row 2, now 3
    ui_exit();
}

static void test_destroy(void)
{
    setup(6, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    move(BX, ROW_Y(1), 0);
    log_[0] = '\0';
    ui_widget_destroy(B);
    pump();
    up(BX, ROW_Y(1));
    expect("A:end0 ");
    ui_exit();
    setup(6, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    move(BX, ROW_Y(1), 0);
    log_[0] = '\0';
    ui_widget_destroy(A);
    pump();
    move(BX, ROW_Y(2), 0);
    up(BX, ROW_Y(2));
    expect("");
    ui_exit();
}

static void test_autoscroll(void)
{
    setup(12, true);
    ui_list_select_none(A);
    ui_list_select(A, 1, true);
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    move(AX + 5, 10 + 4 + 16 * 5 - 4, 0);   // in the bottom band
    assert(ui_list_row_at(A, 30, 2) == 0);
    log_[0] = '\0';
    for (int i = 1; i <= 3; i++) {
        fake_advance(100);
        pump();
        assert(ui_list_row_at(A, 30, 2) == i);
    }
    move(AX + 5, ROW_Y(2), 0);   // out of the band: stops
    fake_advance(300);
    pump();
    assert(ui_list_row_at(A, 30, 2) == 3);
    up(AX + 5, ROW_Y(2));
    ui_exit();
}

static void test_helpers(void)
{
    setup(3, true);
    ui_list_select_none(A);
    assert(ui_list_row_at(A, 30, 2) == 0 && ui_list_row_at(A, 30, 2 + 16 * 2) == 2);
    assert(ui_list_row_at(A, 30, 2 + 16 * 3) == -1);   // below the last row
    assert(ui_list_row_at(A, 1, 5) == -1);             // on the border
    ui_widget *many = ui_list_new(ui_widget_parent(A), 10, 120, 120, 4 + 16 * 3, 0);
    for (int i = 0; i < 8; i++)
        ui_list_add(many, "x", i);
    assert(ui_list_row_at(many, 116, 5) == -1);        // on the scrollbar
    assert(ui_list_row_at(many, 30, 5) == 0);
    quiet(true);
    assert(ui_list_set_drop_row(A, 3) == -1 && errno == EINVAL);
    assert(ui_list_set_drop_row(A, -2) == -1 && errno == EINVAL);
    quiet(false);
    pump();
    fake_clear();
    assert(ui_list_set_drop_row(A, 1) == 0);
    pump();
    assert(fake_count("rect 12,28 116x16 c3") == 1);
    // Removing the row clears it; a row before it shifts it.
    assert(ui_list_set_drop_row(A, 2) == 0);
    assert(ui_list_remove(A, 0) == 0);
    fake_clear();
    ui_widget_invalidate(A);
    pump();
    assert(fake_count("rect 12,28 116x16 c3") == 1);   // now row 1
    assert(ui_list_remove(A, 1) == 0);
    fake_clear();
    ui_widget_invalidate(A);
    pump();
    assert(fake_count("116x16 c3") == 0);   // cleared with its row
    assert(ui_list_set_drop_row(A, -1) == 0);
    ui_exit();
}

static void test_double_click(void)
{
    setup(3, true);
    ui_list_select_none(A);
    fake_press_double(1, UI_BUTTON_LEFT, AX, ROW_Y(1));
    pump();
    up(AX, ROW_Y(1));
    assert(a_activates == 1 && ui_list_is_selected(A, 1));
    fake_press_double(1, UI_BUTTON_LEFT, AX, ROW_Y(2) + 40);   // below the rows
    pump();
    up(AX, ROW_Y(2) + 40);
    assert(a_activates == 1);
    ui_exit();
}

// ---- The tree view as a target (9.9a2) ----
// Tree T at (150, 10), 120 wide, 5 rows tall; node rows are 16 px like the list's.
#define TY(k) (10 + 2 + 16 * (k) + 8)

static ui_widget *T;
static ui_tree_node *f0, *f1, *f2, *k1;   // f0: expandable, no kids; f1: kids; f2: leaf
static int expands, expand_adds;
static bool t_outline = true;

static void tree_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    if (event == UI_DRAG_OVER) {
        ui_drag *d = arg;
        d->effect = UI_DROP_MOVE;
        if (t_outline)
            ui_tree_set_drop_node(w, ui_tree_node_at(w, d->x, d->y));
    } else if (event == UI_EXPAND) {
        expands++;
        if (expand_adds)
            ui_tree_add(w, arg, "kid", 0);
    }
}

static void tree_setup(int extra)
{
    setup(3, true);
    T = ui_tree_new(ui_widget_parent(A), 150, 10, 120, 4 + 16 * 5);
    f0 = ui_tree_add(T, NULL, "f0", 0);
    f1 = ui_tree_add(T, NULL, "f1", 0);
    k1 = ui_tree_add(T, f1, "k1", 0);
    f2 = ui_tree_add(T, NULL, "f2", 0);
    for (int i = 0; i < extra; i++)
        ui_tree_add(T, NULL, "x", 0);
    ui_tree_set_expandable(T, f0, true);
    assert(ui_on(T, UI_DRAG_OVER, tree_event, NULL) == 0);
    assert(ui_on(T, UI_EXPAND, tree_event, NULL) == 0);
    expands = 0;
    expand_adds = 1;
    t_outline = true;
    ui_list_select_none(A);
    ui_list_select(A, 1, true);
    pump();
    down(AX, ROW_Y(1), 0);
    move(AX + 5, ROW_Y(1), 0);
    log_[0] = '\0';
}

static void test_tree_node_at(void)
{
    tree_setup(0);
    // Rows: f0, f1 (closed: k1 hidden), f2.
    assert(ui_tree_node_at(T, 100, 2) == f0);
    assert(ui_tree_node_at(T, 3, 2 + 16) == f1);        // the whole row width counts
    assert(ui_tree_node_at(T, 20, 2 + 16) == f1);       // on the [+] box
    assert(ui_tree_node_at(T, 100, 2 + 32) == f2);      // k1 is hidden
    assert(ui_tree_node_at(T, 100, 2 + 48) == NULL && errno == 0);   // past the last row
    assert(ui_tree_node_at(T, 100, 0) == NULL);         // the border
    up(AX + 5, ROW_Y(1));
    ui_tree_expand(T, f1, true);
    assert(ui_tree_node_at(T, 100, 2 + 32) == k1);
    assert(ui_tree_node_at(T, 100, 2 + 48) == f2);
    ui_exit();
}

static void test_tree_over_and_outline(void)
{
    tree_setup(0);
    move(180, TY(2), 0);          // over f2
    pump();
    fake_clear();
    ui_widget_invalidate(T);
    pump();
    assert(fake_count("rect 185,44 ") == 1);   // f2's outline (row 2)
    move(180, TY(0), 0);
    fake_clear();
    ui_widget_invalidate(T);
    pump();
    assert(fake_count("rect 185,44 ") == 0 && fake_count("rect 185,12 ") == 1);
    // Removing the drop node clears the outline; so does collapsing its parent.
    ui_tree_remove(T, f0);
    fake_clear();
    ui_widget_invalidate(T);
    pump();
    assert(fake_count("rect 185,12 ") == 0);
    t_outline = false;
    assert(ui_tree_set_drop_node(T, k1) == 0);
    ui_tree_expand(T, f1, true);
    ui_tree_expand(T, f1, false);
    ui_tree_expand(T, f1, true);
    fake_clear();
    ui_widget_invalidate(T);
    pump();
    assert(fake_count("rect 201,") == 0);   // k1 (depth 1) is not outlined any more
    // A node of another tree: EINVAL.
    ui_widget *T2 = ui_tree_new(ui_widget_parent(A), 10, 120, 100, 50);
    ui_tree_node *o = ui_tree_add(T2, NULL, "o", 0);
    quiet(true);
    assert(ui_tree_set_drop_node(T, o) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_tree_set_drop_node(T, NULL) == 0);
    up(180, TY(1));
    ui_exit();
}

static void test_tree_auto_expand(void)
{
    tree_setup(0);
    move(180, TY(0), 0);          // over f0 (collapsed, expandable, no kids)
    fake_advance(999);
    pump();
    assert(expands == 0);
    fake_advance(1);
    pump();
    assert(expands == 1 && ui_tree_is_expanded(T, f0));
    // f0 is open (rows: f0, kid, f1, f2). Hovering f1, then another node
    // before the time: the timer restarts.
    move(180, TY(2), 0);
    fake_advance(600);
    pump();
    move(180, TY(3), 0);          // f2, a leaf: nothing to hover
    move(180, TY(2), 0);
    fake_advance(999);
    pump();
    assert(!ui_tree_is_expanded(T, f1));
    fake_advance(1);
    pump();
    assert(ui_tree_is_expanded(T, f1) && expands == 1);   // f1 has kids: no UI_EXPAND
    // Expandable with no kids added: becomes a leaf, no crash.
    expand_adds = 0;
    ui_tree_node *e = ui_tree_add(T, NULL, "e", 0);
    ui_tree_set_expandable(T, e, true);
    ui_tree_show(T, e);
    for (int y = 2; y < 80; y += 16)
        if (ui_tree_node_at(T, 100, y) == e)
            move(180, 10 + y + 8, 0);
    fake_advance(1000);
    pump();
    assert(expands == 2 && !ui_tree_is_expanded(T, e));
    up(AX, ROW_Y(0));
    ui_exit();
}

static void test_tree_hover_ends(void)
{
    tree_setup(0);
    move(180, TY(0), 0);
    move(AX + 5, ROW_Y(1), 0);    // back over the list
    fake_advance(2000);
    pump();
    assert(expands == 0);
    move(180, TY(0), 0);
    up(180, TY(0));               // dropped: the timer is gone
    fake_advance(2000);
    pump();
    assert(expands == 0);
    ui_exit();
}

static void test_tree_autoscroll(void)
{
    tree_setup(8);                // 4 + 8 = 12 rows, 5 visible
    t_outline = false;
    move(180, 10 + 4 + 16 * 5 - 6, 0);   // the bottom band
    log_[0] = '\0';
    ui_tree_node *first = ui_tree_node_at(T, 100, 2);
    assert(first == f0);
    for (int i = 1; i <= 3; i++) {
        fake_advance(100);
        pump();
        assert(ui_tree_node_at(T, 100, 2) == ui_tree_child(T, NULL, i));
    }
    move(180, TY(2), 0);          // out of the band: stops
    fake_advance(300);
    pump();
    assert(ui_tree_node_at(T, 100, 2) == ui_tree_child(T, NULL, 3));
    up(180, TY(2));
    ui_exit();
}

int main(void)
{
    test_threshold();
    test_no_drag_cases();
    test_drop();
    test_cancel();
    test_release_without_move();
    test_source_hidden();
    test_insert_while_pending();
    test_destroy();
    test_autoscroll();
    test_helpers();
    test_double_click();
    test_tree_node_at();
    test_tree_over_and_outline();
    test_tree_auto_expand();
    test_tree_hover_ends();
    test_tree_autoscroll();
    printf("test_ui_drag: all passed\n");
    return 0;
}
