// Drop-down (task 9.2.8): a box showing the chosen item and an arrow; it
// opens a list in a popup (ui_popup.c) to pick from. List only, no typing.
// The rows live here (ui_items); the popup's list box shows the same store
// (ui__list_new_popup) and the ui_list_* calls work on a drop-down too.
#include "ui_internal.h"

#include <errno.h>

#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_TAB 0x2B
#define HID_SPACE 0x2C
#define HID_F4 0x3D
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_ENTER 0x58

#define BORDER 2          // the sunken bevel
#define PAD 3             // between the bevel and the text
#define FIT_MIN_CELLS 10
#define MAX_ROWS 32
#define LIST_BORDER 2     // ui_list.c's border, and its padding below
#define LIST_PAD 2

typedef struct {
    ui_items it;
    int rows;                 // rows the open list shows at most
    ui_widget *popup;         // the open list's window, NULL: closed
    ui_widget *plist;         // the list box in it
    bool color;               // made by ui_color_dropdown_new (ui_color.c)
} dropdown;

static int dropdown_proc(ui_widget *w, int msg, void *arg);

static int selected(const dropdown *d)
{
    for (int i = 0; i < d->it.n; i++) {
        if (d->it.v[i].selected)
            return i;
    }
    return -1;
}

static int widest(ui_widget *w, const dropdown *d)
{
    int max = 0;
    for (int i = 0; i < d->it.n; i++) {
        int tw = ui_text_width(w, d->it.v[i].text);
        max = tw > max ? tw : max;
    }
    return max;
}

// ---- Open and close ------------------------------------------------------------------

static void close_list(ui_widget *w, dropdown *d)
{
    if (d->popup == NULL)
        return;
    ui_widget *p = d->popup;
    d->popup = d->plist = NULL;
    ui__popup_close(p);
    ui_widget_invalidate(w);
}

// Pick row (or none: -1) and close; the program hears of a change only.
static void choose(ui_widget *w, dropdown *d, int row)
{
    int old = selected(d);
    close_list(w, d);
    if (row < 0 || row >= d->it.n || row == old)
        return;
    for (int i = 0; i < d->it.n; i++)
        d->it.v[i].selected = i == row;
    ui_widget_invalidate(w);
    ui_emit(w, UI_CHANGED, NULL);
}

static void list_picked(ui_widget *list, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *w = user;
    choose(w, ui_widget_data(w), ui_list_current(list));
}

// Where the list goes: below the box, above it when the screen's bottom is too
// close, on the side with more room (with fewer rows) when neither fits; x
// moved left to stay on screen. Offsets are from the box's corner.
static int open_list(ui_widget *w, dropdown *d)
{
    if (d->popup != NULL || d->it.n == 0)
        return 0;
    int sw, sh;
    if (!ui__screen_size(&sw, &sh))
        return ui__fail("ui_dropdown_open", EIO, "the screen's size is unknown");
    ui_rect box = ui__screen_rect(w);
    int rh = ui_font_height(w) + 2;
    int rows = d->it.n < d->rows ? d->it.n : d->rows;
    int ph = rows * rh + 2 * LIST_BORDER;
    int below = sh - (box.y + box.h), above = box.y;
    int y;
    if (ph <= below) {
        y = box.h;
    } else if (ph <= above) {
        y = -ph;
    } else {
        int room = below >= above ? below : above;
        rows = (room - 2 * LIST_BORDER) / rh;
        rows = rows < 1 ? 1 : rows;
        ph = rows * rh + 2 * LIST_BORDER;
        y = below >= above ? box.h : -ph;
    }
    int pw = widest(w, d) + 2 * LIST_BORDER + 2 * LIST_PAD + (d->it.n > rows ? UI_SCROLL_SIZE : 0);
    pw = pw < box.w ? box.w : pw > sw ? sw : pw;
    int x = box.x + pw > sw ? sw - pw - box.x : 0;
    if (box.x + x < 0)
        x = -box.x;
    ui_widget *p = ui__popup_open(w, x, y, pw, ph);
    if (p == NULL)
        return -1;
    ui_widget *list = ui__list_new_popup(p, 0, 0, pw, ph, &d->it);
    if (list == NULL) {
        ui__popup_close(p);
        return -1;
    }
    ui_on(list, UI_ACTIVATE, list_picked, w);
    int sel = selected(d);
    ui__list_set_current(list, sel >= 0 ? sel : 0);
    ui_widget_focus(list);
    d->popup = p;
    d->plist = list;
    ui_widget_invalidate(w);
    return 0;
}

// ---- Painting, mouse, keys -------------------------------------------------------------

static void paint(ui_widget *w, const dropdown *d)
{
    bool en = ui_widget_enabled(w), open = d->popup != NULL;
    bool focus = en && !open && ui_widget_has_focus(w);
    int tw = w->w - 2 * BORDER - UI_SCROLL_SIZE, th = w->h - 2 * BORDER;
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(en ? UI_COLOR_FIELD : UI_COLOR_FACE), true);
    if (focus)
        ui_draw_rect(w, BORDER, BORDER, tw, th, ui_color(UI_COLOR_HIGHLIGHT), true);
    int sel = selected(d);
    if (sel >= 0) {
        int fg = ui_color(!en ? UI_COLOR_TEXT_DISABLED
                              : focus ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FIELD_TEXT);
        ui__draw_cut(w, d->it.v[sel].text, PAD, (w->h - ui_font_height(w)) / 2, tw - (PAD - BORDER),
                     fg);
    }
    if (focus)
        ui_draw_focus(w, BORDER, BORDER, tw, th);
    ui__draw_arrow(w, w->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE, th, 1, open, en);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
}

static int mouse_down(ui_widget *w, dropdown *d, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT)
        return 0;
    if (d->popup != NULL)
        close_list(w, d);   // the WM normally closes it first (a press outside)
    else
        open_list(w, d);
    return 1;
}

// Closed: Up, Down, Home, End pick; Alt+Down, F4, Space open.
static int key_closed(ui_widget *w, dropdown *d, const ui_key *k)
{
    int n = d->it.n, sel = selected(d), to;
    if ((k->hid == HID_DOWN && k->mods == UI_MOD_ALT)
        || (k->mods == 0 && (k->hid == HID_F4 || k->hid == HID_SPACE))) {
        open_list(w, d);
        return 1;
    }
    if (k->mods != 0)
        return 0;
    switch (k->hid) {
    case HID_UP: to = sel > 0 ? sel - 1 : sel; break;
    case HID_DOWN: to = sel + 1 < n ? sel + 1 : sel; break;
    case HID_HOME: to = 0; break;
    case HID_END: to = n - 1; break;
    default: return 0;
    }
    if (n > 0 && to != sel)
        choose(w, d, to);
    return 1;
}

// Open: the list got the movement keys already; Enter picks (the list does
// it too), Alt+Up and F4 pick, Esc closes, Tab closes and goes on.
static int key_open(ui_widget *w, dropdown *d, const ui_key *k)
{
    if (k->hid == HID_ESC && k->mods == 0) {
        close_list(w, d);
        return 1;
    }
    if (k->hid == HID_TAB && (k->mods & ~(unsigned)UI_MOD_SHIFT) == 0) {
        close_list(w, d);
        return 0;
    }
    bool enter = (k->hid == HID_ENTER || k->hid == HID_KP_ENTER) && k->mods == 0;
    if (enter || (k->hid == HID_F4 && k->mods == 0) || (k->hid == HID_UP && k->mods == UI_MOD_ALT)) {
        choose(w, d, ui_list_current(d->plist));
        return 1;
    }
    return 0;
}

static int dropdown_proc(ui_widget *w, int msg, void *arg)
{
    dropdown *d = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int min = FIT_MIN_CELLS * ui_text_width(w, "0"), text = widest(w, d);
        s->w = (text > min ? text : min) + 2 * PAD + UI_SCROLL_SIZE;
        s->h = ui_font_height(w) + 2 * PAD;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, d);
        return 1;
    case UI_MSG_SET_TEXT:
        // The text shown is the selected item's.
        ((ui_set_text *)arg)->error = EINVAL;
        ui__fail("ui_widget_set_text", EINVAL, "a drop-down's text is its selected item's");
        return 1;
    case UI_MSG_MOUSE_DOWN:
        return mouse_down(w, d, arg);
    case UI_MSG_MOUSE_MOVE:
    case UI_MSG_MOUSE_UP:
        return ((ui_mouse *)arg)->button == UI_BUTTON_LEFT || msg == UI_MSG_MOUSE_MOVE;
    case UI_MSG_KEY_DOWN:
        return d->popup != NULL ? key_open(w, d, arg) : key_closed(w, d, arg);
    case UI_MSG_POPUP_CLOSED:
        d->popup = d->plist = NULL;
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_ENABLE:
    case UI_MSG_FOCUS_IN:
    case UI_MSG_FOCUS_OUT:
        ui_widget_invalidate(w);
        return msg == UI_MSG_ENABLE;
    case UI_MSG_DESTROY:
        ui__items_clear(&d->it);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls -------------------------------------------------------------

ui_widget *ui_dropdown_new(ui_widget *parent, int x, int y, int w, int h)
{
    ui_widget *n = ui_widget_new(parent, dropdown_proc, x, y, w, h, sizeof(dropdown));
    if (n == NULL)
        return NULL;
    dropdown *d = ui_widget_data(n);
    d->rows = 8;
    n->flags = UI_FOCUSABLE;
    n->auto_w = w == 0;
    n->auto_h = h == 0;
    ui__refit(n);
    return n;
}

static dropdown *dropdown_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != dropdown_proc) {
        ui__fail(fn, EINVAL, "not a drop-down");
        return NULL;
    }
    return ui_widget_data(w);
}

void ui__dropdown_set_color(ui_widget *w)
{
    if (w->proc == dropdown_proc)
        ((dropdown *)ui_widget_data(w))->color = true;
}

bool ui__dropdown_is_color(ui_widget *w)
{
    return w->proc == dropdown_proc && ((dropdown *)ui_widget_data(w))->color;
}

ui_items *ui__dropdown_items(ui_widget *w)
{
    return w->proc == dropdown_proc ? &((dropdown *)ui_widget_data(w))->it : NULL;
}

void ui__dropdown_changed(ui_widget *w)
{
    dropdown *d = ui_widget_data(w);
    ui__refit(w);
    ui_widget_invalidate(w);
    if (d->plist != NULL)
        ui__list_refresh(d->plist);
}

int ui_dropdown_set_rows(ui_widget *w, int rows)
{
    dropdown *d = dropdown_of(w, "ui_dropdown_set_rows");
    if (d == NULL)
        return -1;
    if (rows < 1 || rows > MAX_ROWS)
        return ui__fail("ui_dropdown_set_rows", EINVAL, "%d rows (1-%d)", rows, MAX_ROWS);
    d->rows = rows;
    return 0;
}

int ui_dropdown_open(ui_widget *w, bool open)
{
    dropdown *d = dropdown_of(w, "ui_dropdown_open");
    if (d == NULL)
        return -1;
    if (!open) {
        close_list(w, d);
        return 0;
    }
    if (!ui_widget_enabled(w) || !ui_widget_visible(w))
        return ui__fail("ui_dropdown_open", EINVAL, "the drop-down is disabled or hidden");
    return open_list(w, d);
}

bool ui_dropdown_is_open(ui_widget *w)
{
    dropdown *d = dropdown_of(w, "ui_dropdown_is_open");
    return d != NULL && d->popup != NULL;
}
