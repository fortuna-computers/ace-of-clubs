// Radio button (task 9.2.4). The radios sharing a parent form a group: one
// selected at most, one Tab stop, arrows move the selection. UI_CHANGED
// fires on the radio the user selected; ui_radio_set is silent.
#include "ui_internal.h"

#include <errno.h>

#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52

static int radio_proc(ui_widget *w, int msg, void *arg);

static bool is_radio(ui_widget *w)
{
    return w->proc == radio_proc && !w->dying;
}

static bool on(ui_widget *w)
{
    return ((ui_toggle *)ui_widget_data(w))->on;
}

// Select w and clear the others of its group.
static void select_radio(ui_widget *w)
{
    for (ui_widget *r = w->parent->first; r != NULL; r = r->next) {
        if (!is_radio(r))
            continue;
        ui_toggle *t = ui_widget_data(r);
        if (t->on != (r == w)) {
            t->on = r == w;
            ui_widget_invalidate(r);
        }
    }
}

static void box(ui_widget *w, int y, int inner, int mark, bool selected)
{
    ui_draw_circle(w, 6, y + 6, 6, inner, true);
    ui_draw_circle(w, 6, y + 6, 6, ui_color(UI_COLOR_EDGE), false);
    if (selected)
        ui_draw_circle(w, 6, y + 6, 2, mark, true);
}

static void activate(ui_widget *w)
{
    if (on(w))
        return;
    select_radio(w);
    ui_emit(w, UI_CHANGED, NULL);
}

// Counts for the group's Tab stop and the arrows.
static bool usable(ui_widget *r)
{
    return is_radio(r) && ui_widget_enabled(r) && ui_widget_visible(r);
}

// The Tab stop of w's group: its selected radio, or the first when none is.
static bool tab_stop(ui_widget *w)
{
    ui_widget *first = NULL;
    for (ui_widget *r = w->parent->first; r != NULL; r = r->next) {
        if (!usable(r))
            continue;
        if (on(r))
            return r == w;
        if (first == NULL || ui__tab_before(r, first))
            first = r;
    }
    return first == w;
}

// The usable radio after (dir 1) or before (-1) w in Tab order, wrapping;
// w itself when it is the only one.
static ui_widget *step(ui_widget *w, int dir)
{
    ui_widget *best = NULL, *edge = NULL;   // nearest in the direction; the far end
    for (ui_widget *r = w->parent->first; r != NULL; r = r->next) {
        if (r == w || !usable(r))
            continue;
        bool beyond = dir > 0 ? ui__tab_before(w, r) : ui__tab_before(r, w);
        if (beyond && (best == NULL || (dir > 0 ? ui__tab_before(r, best) : ui__tab_before(best, r))))
            best = r;
        if (edge == NULL || (dir > 0 ? ui__tab_before(r, edge) : ui__tab_before(edge, r)))
            edge = r;
    }
    if (best != NULL)
        return best;
    return edge != NULL ? edge : w;
}

static int radio_proc(ui_widget *w, int msg, void *arg)
{
    static const ui_toggle_ops ops = { box, activate };
    if (msg == UI_MSG_TAB_STOP)
        return tab_stop(w);
    if (msg == UI_MSG_KEY_DOWN) {
        ui_key *k = arg;
        int dir = k->mods != 0 ? 0
                  : (k->hid == HID_UP || k->hid == HID_LEFT) ? -1
                  : (k->hid == HID_DOWN || k->hid == HID_RIGHT) ? 1 : 0;
        if (dir != 0) {
            ui_widget *to = step(w, dir);
            if (to != w) {
                select_radio(to);
                ui__set_focus(ui__root(w), to);
                ui_emit(to, UI_CHANGED, NULL);
            }
            return 1;
        }
    }
    return ui__toggle_proc(w, msg, arg, &ops);
}

ui_widget *ui_radio_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    return ui__text_widget_new("ui_radio_new", parent, radio_proc, x, y, w, h, text,
                               sizeof(ui_toggle), UI_FOCUSABLE);
}

static bool check(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return false;
    if (w->proc != radio_proc) {
        ui__fail(fn, EINVAL, "not a radio button");
        return false;
    }
    return true;
}

int ui_radio_set(ui_widget *w)
{
    if (!check(w, "ui_radio_set"))
        return -1;
    select_radio(w);
    return 0;
}

bool ui_radio_get(ui_widget *w)
{
    return check(w, "ui_radio_get") && on(w);
}

ui_widget *ui_radio_selected(ui_widget *parent)
{
    if (!ui__alive(parent, "ui_radio_selected"))
        return NULL;
    errno = 0;
    for (ui_widget *r = parent->first; r != NULL; r = r->next)
        if (is_radio(r) && on(r))
            return r;
    return NULL;
}
