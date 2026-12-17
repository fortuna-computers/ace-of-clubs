// Input (ui_internal.h): the card's mouse and keyboard events routed to
// widgets, the keyboard focus and the Tab order.
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdlib.h>


// ---- Focus and Tab order ------------------------------------------------------

static bool focusable(ui_widget *w)
{
    return w->parent != NULL && !w->dying && (w->flags & UI_FOCUSABLE) && ui_widget_enabled(w)
           && ui_widget_visible(w);
}

// a before b in Tab order.
bool ui__tab_before(const ui_widget *a, const ui_widget *b)
{
    if (a->tab_as != NULL)
        a = a->tab_as;
    if (b->tab_as != NULL)
        b = b->tab_as;
    return a->tab_index != b->tab_index ? a->tab_index < b->tab_index : a->serial < b->serial;
}

typedef struct {
    ui_widget *first, *last;   // in Tab order
    ui_widget *after;          // the first one after `from`
    ui_widget *before;         // the last one before `from`
    const ui_widget *from;
} tab_scan;

// A candidate for Tab: focusable, and willing (UI_MSG_TAB_STOP: a radio
// group is one stop).
static bool tab_candidate(ui_widget *w)
{
    return focusable(w) && ui__send(w, UI_MSG_TAB_STOP, NULL) == 1;
}

static void scan(ui_widget *w, void *ctx)
{
    tab_scan *s = ctx;
    if (!tab_candidate(w))
        return;
    if (s->first == NULL || ui__tab_before(w, s->first))
        s->first = w;
    if (s->last == NULL || ui__tab_before(s->last, w))
        s->last = w;
    if (s->from == NULL || w == s->from)
        return;
    if (ui__tab_before(s->from, w) && (s->after == NULL || ui__tab_before(w, s->after)))
        s->after = w;
    if (ui__tab_before(w, s->from) && (s->before == NULL || ui__tab_before(s->before, w)))
        s->before = w;
}

void ui__set_focus(ui_widget *root, ui_widget *w)
{
    ui_widget *old = root->win->focus;
    if (old == w)
        return;
    root->win->focus = w;
    if (old != NULL && !old->dying) {
        ui__send(old, UI_MSG_FOCUS_OUT, NULL);
        ui_widget_invalidate(old);
    }
    if (w != NULL) {
        ui__send(w, UI_MSG_FOCUS_IN, NULL);
        ui_widget_invalidate(w);
    }
}

bool ui__focus_next(ui_widget *root, int dir)
{
    tab_scan s = { .from = root->win->focus };
    ui__visit(root, scan, &s);
    if (s.first == NULL)
        return false;
    ui_widget *to;
    if (s.from == NULL || !focusable(root->win->focus))
        to = dir > 0 ? s.first : s.last;
    else if (dir > 0)
        to = s.after != NULL ? s.after : s.first;
    else
        to = s.before != NULL ? s.before : s.last;
    ui__set_focus(root, to);
    return true;
}

void ui__focus_fix(ui_widget *root)
{
    if (root->dying)
        return;
    ui_widget *f = root->win->focus;
    if (f != NULL && focusable(f))
        return;
    // From where it was: the next one in Tab order (or the first).
    tab_scan s = { .from = f };
    ui__visit(root, scan, &s);
    ui__set_focus(root, s.after != NULL ? s.after : s.first);
}

void ui__forget(ui_widget *w)
{
    ui__drag_forget(w);
    if (ui_g.hover == w)
        ui_g.hover = NULL;
    ui_widget *root = ui__root(w);
    if (root->win == NULL)
        return;
    ui__popup_forget(w);
    if (root->win->capture == w)
        root->win->capture = NULL;
    if (w->dying && root->win->def == w)
        root->win->def = NULL;
    if (w->dying && root->win->cancel == w)
        root->win->cancel = NULL;
}

int ui_widget_focus(ui_widget *w)
{
    if (!ui__alive(w, "ui_widget_focus"))
        return -1;
    if (!focusable(w))
        return ui__fail("ui_widget_focus", EINVAL,
                        "the widget isn't focusable, enabled and visible (or is a window)");
    ui__set_focus(ui__root(w), w);
    return 0;
}

bool ui_widget_has_focus(ui_widget *w)
{
    if (!ui__valid(w, "ui_widget_has_focus"))
        return false;
    ui_widget *root = ui__root(w);
    return root->win != NULL && root->win->focus == w && root->win->keyboard;
}

// ---- Mouse ------------------------------------------------------------------

// The topmost visible widget at (x, y), window coordinates; NULL outside w.
static ui_widget *hit(ui_widget *w, int x, int y, int ox, int oy)
{
    if (w->hidden || w->dying)
        return NULL;
    if (w->parent != NULL) {
        ox += w->x;
        oy += w->y;
    }
    if (x < ox || y < oy || x >= ox + w->w || y >= oy + w->h)
        return NULL;
    for (ui_widget *c = w->last; c != NULL; c = c->prev) {
        ui_widget *h = hit(c, x, y, ox, oy);
        if (h != NULL)
            return h;
    }
    return w->see_through ? NULL : w;
}

ui_widget *ui__hit(ui_widget *root, int x, int y)
{
    return hit(root, x, y, 0, 0);
}

static ui_mouse mouse_at(ui_widget *w, int x, int y, unsigned mods)
{
    ui_rect r = ui__abs_rect(w);
    return (ui_mouse){ .x = x - r.x, .y = y - r.y, .mods = mods };
}

// Send a mouse message, unless w is disabled.
static void mouse_send(ui_widget *w, int msg, ui_mouse *m)
{
    if (w != NULL && !w->dying && ui_widget_enabled(w))
        ui__send(w, msg, m);
}

// The owner window holds the pointer from a press while its popup is open:
// the popup's widgets get motion and the release, in the popup's own
// coordinates (press-drag-release). The widget of the popup under the
// pointer, or NULL.
static ui_widget *popup_under(ui_widget *root, int x, int y, int *px, int *py)
{
    ui_widget *p = root->win->popup;
    if (p == NULL || root->win->capture == NULL)
        return NULL;
    *px = root->win->gx + x - p->win->gx;
    *py = root->win->gy + y - p->win->gy;
    ui_widget *h = hit(p, *px, *py, 0, 0);
    return h == p ? NULL : h;
}

static void hover(ui_widget *w)
{
    if (w == ui_g.hover)
        return;
    ui_widget *old = ui_g.hover;
    ui_g.hover = w;
    if (old != NULL && !old->dying && ui_widget_enabled(old))
        ui__send(old, UI_MSG_LEAVE, NULL);
    if (w != NULL && ui_widget_enabled(w))
        ui__send(w, UI_MSG_ENTER, NULL);
}

static void wheel(ui_widget *root, const FcEvent *ev)
{
    int x = ev->mouse_button.x, y = ev->mouse_button.y;
    for (ui_widget *w = hit(root, x, y, 0, 0); w != NULL; w = w->parent) {
        if (!ui_widget_enabled(w))
            continue;
        ui_mouse m = mouse_at(w, x, y, ev->modifiers);
        m.wheel = ev->mouse_button.button == FC_BUTTON_WHEEL_UP ? 1 : -1;
        if (ui__send(w, UI_MSG_WHEEL, &m) == 1)
            break;
    }
}

// After a right press's MOUSE_DOWN: UI_MSG_CONTEXT to the widget under the
// pointer (x, y: window coordinates).
static void context_press(ui_widget *root, ui_widget *under, int b, int x, int y)
{
    if (b != UI_BUTTON_RIGHT || root->dying)
        return;
    ui_widget *w = under != NULL && !under->dying ? under : root;
    ui_rect r = ui__abs_rect(w);
    ui__context(w, x - r.x, y - r.y, false);
}

static void button(ui_widget *root, const FcEvent *ev)
{
    ui_win *win = root->win;
    int b = ev->mouse_button.button;
    int x = ev->mouse_button.x, y = ev->mouse_button.y;
    if (b == FC_BUTTON_WHEEL_UP || b == FC_BUTTON_WHEEL_DOWN) {
        if (ev->pressed)
            wheel(root, ev);
        return;
    }
    if (b > FC_BUTTON_MIDDLE)
        return;
    ui_widget *under = hit(root, x, y, 0, 0);
    if (ev->pressed) {
        bool first = win->capture == NULL;
        win->buttons |= 1u << b;
        if (under != NULL && focusable(under))
            ui__set_focus(root, under);
        if (!first) {
            ui_widget *to = win->capture;
            ui_mouse m = mouse_at(to, x, y, ev->modifiers);
            m.button = b;
            m.double_click = ev->mouse_button.double_click;
            mouse_send(to, UI_MSG_MOUSE_DOWN, &m);
            context_press(root, under, b, x, y);
            return;
        }
        // The first press: from the widget under the pointer up through its
        // parents, the first to handle it takes the mouse (a label on a
        // clickable panel passes the click on). If none does, the widget
        // under the pointer keeps it, so its UP still arrives.
        win->capture = under;
        for (ui_widget *w = under; w != NULL && !w->dying; w = w->parent) {
            if (!ui_widget_enabled(w))
                continue;
            ui_mouse m = mouse_at(w, x, y, ev->modifiers);
            m.button = b;
            m.double_click = ev->mouse_button.double_click;
            if (ui__send(w, UI_MSG_MOUSE_DOWN, &m) == 1) {
                if (!w->dying)
                    win->capture = w;
                break;
            }
        }
        context_press(root, under, b, x, y);
        return;
    }
    if (!(win->buttons & (1u << b)))
        return;   // pressed elsewhere (another window, the frame)
    win->buttons &= ~(1u << b);
    if (b == FC_BUTTON_LEFT)
        ui__drag_release(root, x, y, ev->modifiers);
    if (root->dying)
        return;
    int px, py;
    ui_widget *pw = popup_under(root, x, y, &px, &py);
    if (pw != NULL) {
        ui_mouse m = mouse_at(pw, px, py, ev->modifiers);
        m.button = b;
        m.inside = true;
        mouse_send(pw, UI_MSG_MOUSE_UP, &m);
    }
    ui_widget *to = win->capture;
    if (win->buttons == 0)
        win->capture = NULL;
    if (to != NULL && !to->dying) {
        ui_mouse m = mouse_at(to, x, y, ev->modifiers);
        m.button = b;
        ui_rect c = ui__clip_rect(to);
        m.inside = ui_widget_visible(to) && x >= c.x && y >= c.y && x < c.x + c.w
                   && y < c.y + c.h;
        mouse_send(to, UI_MSG_MOUSE_UP, &m);
    }
    if (win->buttons == 0 && !root->dying)
        hover(hit(root, x, y, 0, 0));
}

static void motion(ui_widget *root, const FcEvent *ev)
{
    int x = ev->mouse_motion.x, y = ev->mouse_motion.y;
    if (ui__drag_motion(root, x, y, ev->modifiers, ev->mouse_motion.buttons))
        return;
    ui_widget *to = root->win->capture;
    int px, py;
    ui_widget *pw = popup_under(root, x, y, &px, &py);
    if (root->win->popup != NULL && to != NULL) {
        if (pw != NULL) {
            ui_mouse m = mouse_at(pw, px, py, ev->modifiers);
            m.buttons = ev->mouse_motion.buttons;
            mouse_send(pw, UI_MSG_MOUSE_MOVE, &m);
        }
        return;
    }
    if (to == NULL) {
        to = hit(root, x, y, 0, 0);
        hover(to);
    }
    if (to == NULL || to->dying)
        return;
    ui_mouse m = mouse_at(to, x, y, ev->modifiers);
    m.buttons = ev->mouse_motion.buttons;
    mouse_send(to, UI_MSG_MOUSE_MOVE, &m);
}

// ---- Keyboard -----------------------------------------------------------------

static void utf8_of(uint32_t ch, char out[5])
{
    int n = 0;
    if (ch == 0) {
    } else if (ch < 0x80) {
        out[n++] = (char)ch;
    } else if (ch < 0x800) {
        out[n++] = (char)(0xC0 | ch >> 6);
        out[n++] = (char)(0x80 | (ch & 0x3F));
    } else if (ch < 0x10000) {
        out[n++] = (char)(0xE0 | ch >> 12);
        out[n++] = (char)(0x80 | (ch >> 6 & 0x3F));
        out[n++] = (char)(0x80 | (ch & 0x3F));
    } else if (ch < 0x110000) {
        out[n++] = (char)(0xF0 | ch >> 18);
        out[n++] = (char)(0x80 | (ch >> 12 & 0x3F));
        out[n++] = (char)(0x80 | (ch >> 6 & 0x3F));
        out[n++] = (char)(0x80 | (ch & 0x3F));
    }
    out[n] = '\0';
}

// msg to w, then its parents, until one handles it: 1 when one did.
static int bubble(ui_widget *w, int msg, ui_key *k)
{
    for (; w != NULL; w = w->parent) {
        if (w->dying)
            return 1;   // destroyed meanwhile: the key is spent
        if (ui_widget_enabled(w) && ui__send(w, msg, k) == 1)
            return 1;
    }
    return 0;
}

static void key(ui_widget *root, const FcEvent *ev)
{
    if (ev->pressed && ui__drag_key(root, ev->key.hid))
        return;
    ui__focus_fix(root);
    ui_widget *to = root->win->focus != NULL ? root->win->focus : root;
    ui_key k = { .hid = ev->key.hid, .mods = ev->modifiers, .ch = ev->key.ch };
    utf8_of(k.ch, k.utf8);
    if (ev->pressed && root->win->popup != NULL && ui__popup_key(root, &k) == 1)
        return;
    bool context = (k.hid == HID_F10 && k.mods == UI_MOD_SHIFT)
                   || (k.hid == HID_MENU && k.mods == 0);
    if (ev->pressed && context) {   // the focused widget's context menu
        ui__context(to, 0, to->h, true);
        return;
    }
    if (!ev->pressed) {
        if (ui_widget_enabled(to))
            ui__send(to, UI_MSG_KEY_UP, &k);
        return;
    }
    if (bubble(to, UI_MSG_KEY_DOWN, &k) == 0 && k.ch != 0 && !to->dying)
        bubble(to, UI_MSG_CHAR, &k);
}

void ui__card_event(ui_widget *root, const FcEvent *ev)
{
    switch (ev->type) {
    case FC_EV_KEYBOARD:
        key(root, ev);
        break;
    case FC_EV_MOUSE_BUTTON:
        if (ev->part == FC_PART_CLIENT)
            button(root, ev);
        break;
    case FC_EV_MOUSE_MOTION:
        if (ev->part == FC_PART_CLIENT)
            motion(root, ev);
        break;
    case FC_EV_EXPOSE:
        if (ev->part == FC_PART_CLIENT)
            ui__invalidate_area(root, (ui_rect){ ev->expose.x, ev->expose.y, ev->expose.w,
                                                 ev->expose.h });
        break;
    default:
        break;
    }
}
