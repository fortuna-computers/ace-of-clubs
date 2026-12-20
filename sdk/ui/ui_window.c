// Windows (ui_internal.h): created on the WM, the window proc (the face,
// Tab, Enter and Esc), and the WM's events for them.
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>


// Enter / Esc: DEFAULT_KEY to the window's default / cancel widget.
static int default_key(ui_widget *target, ui_key *k)
{
    if (target == NULL || target->dying || !ui_widget_enabled(target)
        || !ui_widget_visible(target))
        return 0;
    ui__send(target, UI_MSG_DEFAULT_KEY, k);
    return 1;
}

int ui__window_default_key(ui_widget *w, ui_key *k)
{
    return default_key(ui__root(w)->win->def, k);
}

// The root widget's proc: paints the face; handles the keys nobody did.
static int window_proc(ui_widget *w, int msg, void *arg)
{
    switch (msg) {
    case UI_MSG_PAINT:
        ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_FACE), true);
        return 1;
    case UI_MSG_KEY_DOWN: {
        ui_key *k = arg;
        unsigned others = k->mods & ~(unsigned)UI_MOD_SHIFT;
        if (k->hid == HID_TAB && others == 0) {
            ui__focus_next(w, (k->mods & UI_MOD_SHIFT) ? -1 : 1);
            return 1;
        }
        if ((k->hid == HID_ENTER || k->hid == HID_KP_ENTER) && k->mods == 0)
            return default_key(w->win->def, k);
        if (k->hid == HID_ESC && k->mods == 0) {
            if (w->win->cancel == NULL && w->win->dialog && !w->win->ended)
                return ui_dialog_end(w, UI_ID_CANCEL) == 0;
            return default_key(w->win->cancel, k);
        }
        return 0;
    }
    }
    return ui_default_proc(w, msg, arg);
}

ui_window *ui_window_new(const char *title, int w, int h, unsigned flags)
{
    return ui__window_new("ui_window_new", title, w, h, flags, 0, false);
}

ui_window *ui__window_new(const char *fn, const char *title, int w, int h, unsigned flags,
                          int owner, bool modal)
{
    if (!ui_g.connected) {
        ui__fail(fn, ENOTCONN, "ui_init has not been called");
        return NULL;
    }
    if (w <= 0 || h <= 0 || w > 32767 || h > 32767) {
        ui__fail(fn, EINVAL, "size %dx%d", w, h);
        return NULL;
    }
    if (flags & ~(unsigned)UI_RESIZABLE) {
        ui__fail(fn, EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    if (title == NULL)
        title = "";
    if (strlen(title) > WM_TITLE_MAX) {
        ui__fail(fn, EINVAL, "title longer than %d bytes", WM_TITLE_MAX);
        return NULL;
    }
    int id = uib_window_create(title, w, h, (uint8_t)ui_color(UI_COLOR_FACE),
                               !(flags & UI_RESIZABLE), owner, modal);
    if (id < 0) {
        int err = errno;
        ui__fail(fn, err, "the WM refused \"%s\" %dx%d: %s", title, w, h, strerror(err));
        return NULL;
    }
    ui_widget *root = ui__window_make(id, w, h);
    if (root == NULL) {
        uib_window_destroy(id);
        ui__fail(fn, ENOMEM, "out of memory");
    }
    return root;
}

// The root widget for the WM window id (a window or a popup).
ui_widget *ui__window_make(int id, int w, int h)
{
    ui_widget *root = calloc(1, sizeof *root);
    ui_win *win = calloc(1, sizeof *win);
    if (root == NULL || win == NULL) {
        free(root);
        free(win);
        return NULL;
    }
    win->id = id;
    *root = (ui_widget){ .magic = UI_MAGIC, .proc = window_proc, .w = w, .h = h,
                         .serial = ++ui_g.serial, .win = win };
    root->tab_index = (int)root->serial;
    // Last in the list: windows are handled in creation order.
    ui_widget **link = &ui_g.windows;
    while (*link != NULL)
        link = &(*link)->win->next;
    *link = root;
    ui__invalidate_all(root);
    ui__send(root, UI_MSG_CREATE, NULL);
    return root;
}

// win is a live window: false after logging.
static bool window_ok(ui_window *win, const char *fn)
{
    if (!ui__alive(win, fn))
        return false;
    if (win->win == NULL) {
        ui__fail(fn, EINVAL, "not a window");
        return false;
    }
    return true;
}

int ui_window_set_title(ui_window *win, const char *title)
{
    if (!window_ok(win, "ui_window_set_title"))
        return -1;
    if (title == NULL)
        title = "";
    if (strlen(title) > WM_TITLE_MAX)
        return ui__fail("ui_window_set_title", EINVAL, "title longer than %d bytes",
                        WM_TITLE_MAX);
    if (uib_window_title(win->win->id, title) < 0)
        return ui__fail("ui_window_set_title", errno, "window %d: %s", win->win->id,
                        strerror(errno));
    return 0;
}

int ui_window_resize(ui_window *win, int w, int h)
{
    if (!window_ok(win, "ui_window_resize"))
        return -1;
    if (w < 1 || h < 1 || w > 32767 || h > 32767)
        return ui__fail("ui_window_resize", EINVAL, "size %dx%d: both must be 1-32767", w, h);
    if (uib_window_configure(win->win->id, win->win->gx, win->win->gy, w, h) < 0)
        return ui__fail("ui_window_resize", errno, "window %d: %s", win->win->id,
                        strerror(errno));
    return 0;
}

int ui_window_set_menu(ui_window *win, const wm_menu_item *items, size_t n)
{
    if (!window_ok(win, "ui_window_set_menu"))
        return -1;
    if (items == NULL && n > 0)
        return ui__fail("ui_window_set_menu", EINVAL, "no items (NULL)");
    if (uib_menu_set(win->win->id, items, n) < 0)
        return ui__fail("ui_window_set_menu", errno, "window %d: %s", win->win->id,
                        strerror(errno));
    return 0;
}

int ui_window_id(ui_window *win)
{
    return window_ok(win, "ui_window_id") ? win->win->id : -1;
}

// w is NULL, or a live widget of the window win (checked by the caller).
static int set_key_widget(ui_window *win, ui_widget *w, ui_widget **slot, const char *fn)
{
    if (w != NULL && !ui__alive(w, fn))
        return -1;
    if (w != NULL && ui__root(w) != win)
        return ui__fail(fn, EINVAL, "the widget is in another window");
    *slot = w;
    return 0;
}

int ui_window_set_default(ui_window *win, ui_widget *w)
{
    if (!window_ok(win, "ui_window_set_default"))
        return -1;
    return set_key_widget(win, w, &win->win->def, "ui_window_set_default");
}

int ui_window_set_cancel(ui_window *win, ui_widget *w)
{
    if (!window_ok(win, "ui_window_set_cancel"))
        return -1;
    return set_key_widget(win, w, &win->win->cancel, "ui_window_set_cancel");
}

ui_widget *ui_window_default(ui_window *win)
{
    return window_ok(win, "ui_window_default") ? win->win->def : NULL;
}

ui_widget *ui_window_focused(ui_window *win)
{
    if (!window_ok(win, "ui_window_focused"))
        return NULL;
    ui_widget *f = win->win->focus;
    return f != NULL && !f->dying ? f : NULL;
}

ui_widget *ui__window_by_id(int id)
{
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->id == id && !r->dying)
            return r;
    }
    return NULL;
}

int ui__live_windows(void)
{
    int n = 0;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next)
        n += !r->dying;
    return n;
}

// ---- The WM's events ---------------------------------------------------------

static void geometry(ui_widget *root, const wm_rect *g)
{
    bool moved = g->x != root->win->gx || g->y != root->win->gy;
    root->win->gx = g->x;
    root->win->gy = g->y;
    if (g->w == root->w && g->h == root->h) {
        if (moved)
            ui__popup_dismiss(root);   // its popup would be left behind
        return;
    }
    ui__popup_dismiss(root);
    root->w = g->w;
    root->h = g->h;
    ui__invalidate_all(root);
    ui_size s = { g->w, g->h };
    ui_emit(root, UI_RESIZED, &s);
}

static void keyboard(ui_widget *root, bool on)
{
    if (!on)
        ui__popup_dismiss(root);
    root->win->keyboard = on;
    if (root->win->focus != NULL)
        ui_widget_invalidate(root->win->focus);
    ui_emit(root, UI_FOCUS, &on);
}

static void send_lost(ui_widget *w, void *ctx)
{
    (void)ctx;
    if (!w->dying)
        ui__send(w, UI_MSG_LOST, NULL);
}

static void lost(void)
{
    ui__art_lost();
    ui__font_lost();   // before the widgets and the program draw with them
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->dying)
            continue;
        ui__popup_dismiss(r);
        ui__visit(r, send_lost, NULL);   // widgets that upload their own images (ui_view)
        ui_emit(r, UI_LOST, NULL);
        ui__invalidate_all(r);
    }
}

void ui__window_event(const wm_event *ev)
{
    if (ev->type == WM_EV_LOST) {
        lost();
        return;
    }
    if (ev->type == WM_EV_THEME_CHANGED) {
        ui__theme_changed();
        return;
    }
    if (ev->type == WM_EV_SCREEN)
        return;   // uib_screen reads wm_screen() on demand
    if (ev->type == WM_EV_MENU_POPUP_DONE) {
        ui__menu_done(ev);
        return;
    }
    if (ev->type == WM_EV_ERROR) {
        if (ev->error.msg_type == WM_MENU_POPUP)
            ui__menu_refused(ev->error.id);
        ui__fail("ui_dispatch", ev->error.err, "the WM refused %s for window or slot %u: %s",
                 wm_msg_name(ev->error.msg_type), ev->error.id, strerror(ev->error.err));
        return;
    }
    ui_widget *root = ui__window_by_id(ev->type == WM_EV_MENU ? ev->menu.window : ev->window);
    if (root == NULL)
        return;   // a window destroyed meanwhile
    switch (ev->type) {
    case WM_EV_CARD:
        ui__card_event(root, &ev->card);
        break;
    case WM_EV_GEOMETRY:
        geometry(root, &ev->geometry);
        break;
    case WM_EV_FOCUS:
        keyboard(root, ev->focus_in);
        break;
    case WM_EV_CLOSE_REQUESTED:
        // No callback: destroyed (a dialog: ended with UI_ID_CANCEL).
        if (ui_emit(root, UI_CLOSE, NULL) == 0)
            ui_widget_destroy(root);
        break;
    case WM_EV_MENU: {
        int id = ev->menu.id;
        ui_emit(root, UI_MENU, &id);
        break;
    }
    case WM_EV_STATE:
        ui__popup_dismiss(root);
        break;
    case WM_EV_POPUP_OUTSIDE:
        ui__popup_outside(root);
        break;
    default:
        break;
    }
}
