// The widget tree (ui_internal.h): create, deferred destroy, move, enable,
// show, flags, user data and the program's callbacks.
#include "ui_internal.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ui_state ui_g;

// ---- Checks and errors ------------------------------------------------------

int ui__fail(const char *fn, int err, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "ui: %s: ", fn);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    errno = err;
    return -1;
}

bool ui__valid(ui_widget *w, const char *fn)
{
    if (w == NULL) {
        ui__fail(fn, EINVAL, "no widget (NULL)");
        return false;
    }
    if (w->magic != UI_MAGIC) {
        ui__fail(fn, EINVAL, "not a widget (freed?)");
        return false;
    }
    return true;
}

bool ui__alive(ui_widget *w, const char *fn)
{
    if (!ui__valid(w, fn))
        return false;
    if (w->dying) {
        ui__fail(fn, EINVAL, "widget is being destroyed");
        return false;
    }
    return true;
}

int ui__send(ui_widget *w, int msg, void *arg)
{
    ui_g.depth++;
    int r = w->proc(w, msg, arg);
    ui_g.depth--;
    return r;
}

// ---- Rectangles -------------------------------------------------------------

bool ui__empty(ui_rect r)
{
    return r.w <= 0 || r.h <= 0;
}

ui_rect ui__intersect(ui_rect a, ui_rect b)
{
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    if (x1 <= x0 || y1 <= y0)
        return (ui_rect){ 0, 0, 0, 0 };
    return (ui_rect){ x0, y0, x1 - x0, y1 - y0 };
}

ui_rect ui__bounds(ui_rect a, ui_rect b)
{
    if (ui__empty(a))
        return ui__empty(b) ? (ui_rect){ 0, 0, 0, 0 } : b;
    if (ui__empty(b))
        return a;
    int x0 = a.x < b.x ? a.x : b.x;
    int y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (ui_rect){ x0, y0, x1 - x0, y1 - y0 };
}

ui_widget *ui__root(ui_widget *w)
{
    while (w->parent != NULL)
        w = w->parent;
    return w;
}

ui_rect ui__abs_rect(ui_widget *w)
{
    ui_rect r = { 0, 0, w->w, w->h };
    for (ui_widget *p = w; p->parent != NULL; p = p->parent) {
        r.x += p->x;
        r.y += p->y;
    }
    return r;
}

ui_rect ui__clip_rect(ui_widget *w)
{
    ui_rect r = ui__abs_rect(w);
    for (ui_widget *p = w->parent; p != NULL; p = p->parent)
        r = ui__intersect(r, ui__abs_rect(p));
    return r;
}

bool ui__in_subtree(ui_widget *w, ui_widget *top)
{
    for (; w != NULL; w = w->parent) {
        if (w == top)
            return true;
    }
    return false;
}

void ui__visit(ui_widget *w, ui__visit_fn fn, void *ctx)
{
    fn(w, ctx);
    for (ui_widget *c = w->first; c != NULL; c = c->next)
        ui__visit(c, fn, ctx);
}

// ---- Create and destroy -----------------------------------------------------

ui_widget *ui_widget_new(ui_widget *parent, ui_proc proc, int x, int y, int w, int h,
                         size_t data_size)
{
    if (!ui__alive(parent, "ui_widget_new"))
        return NULL;
    if (proc == NULL) {
        ui__fail("ui_widget_new", EINVAL, "no proc (NULL)");
        return NULL;
    }
    if (w < 0 || h < 0) {
        ui__fail("ui_widget_new", EINVAL, "negative size %dx%d", w, h);
        return NULL;
    }
    ui_widget *n = calloc(1, sizeof *n + data_size);
    if (n == NULL) {
        ui__fail("ui_widget_new", ENOMEM, "out of memory (%zu bytes of data)", data_size);
        return NULL;
    }
    *n = (ui_widget){ .magic = UI_MAGIC, .parent = parent, .proc = proc, .x = x, .y = y,
                      .w = w, .h = h, .serial = ++ui_g.serial };
    n->tab_index = (int)n->serial;
    n->prev = parent->last;
    if (parent->last != NULL)
        parent->last->next = n;
    else
        parent->first = n;
    parent->last = n;
    ui_widget_invalidate(n);
    ui__send(n, UI_MSG_CREATE, NULL);
    return n;
}

void *ui_widget_data(ui_widget *w)
{
    return ui__valid(w, "ui_widget_data") ? w->data : NULL;
}

int ui_default_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_SET_TEXT) {
        ui_set_text *st = arg;
        char *copy = strdup(st->text);
        if (copy == NULL) {
            st->error = ENOMEM;
            return 1;
        }
        free(w->text);
        w->text = copy;
        ui__refit(w);
        ui_widget_invalidate(w);
        return 1;
    }
    if (msg == UI_MSG_CONTEXT)
        return ui_emit(w, UI_CONTEXT, arg) == 1;
    return msg == UI_MSG_TAB_STOP;
}

static void mark_dying(ui_widget *w, void *ctx)
{
    (void)ctx;
    w->dying = true;
    ui__forget(w);
}

void ui__destroy_tree(ui_widget *root)
{
    ui__visit(root, mark_dying, NULL);
    ui_g.reap = true;
}

int ui_widget_destroy(ui_widget *w)
{
    if (!ui__alive(w, "ui_widget_destroy"))
        return -1;
    ui_widget *root = ui__root(w);
    if (w == root && root->win != NULL && ui__dialog_destroying(root))
        return 0;   // a dialog: ended, which destroyed it
    if (w != root && ui_widget_visible(w))
        ui__invalidate_area(root, ui__clip_rect(w));   // what lies under it shows
    ui__destroy_tree(w);
    if (w != root)
        ui__focus_fix(root);
    if (ui_g.depth == 0)
        ui__reap();
    return 0;
}

// Free w's tree: DESTROY to each, children first.
static void free_tree(ui_widget *w)
{
    while (w->first != NULL) {
        ui_widget *c = w->first;
        w->first = c->next;
        free_tree(c);
    }
    ui__send(w, UI_MSG_DESTROY, NULL);
    // UI_DESTROYED: ui_emit refuses a dying widget, so look the callback up here.
    for (int i = 0; i < w->nhandlers; i++) {
        if (w->handlers[i].event == UI_DESTROYED) {
            ui_handler h = w->handlers[i];
            ui_g.depth++;
            h.cb(w, UI_DESTROYED, NULL, h.user);
            ui_g.depth--;
            break;
        }
    }
    if (ui_g.hover == w)
        ui_g.hover = NULL;
    free(w->handlers);
    free(w->text);
    w->magic = 0;
    free(w);
}

static void unlink_child(ui_widget *c)
{
    ui_widget *p = c->parent;
    if (c->prev != NULL)
        c->prev->next = c->next;
    else
        p->first = c->next;
    if (c->next != NULL)
        c->next->prev = c->prev;
    else
        p->last = c->prev;
}

// Free the dying children of w (and deeper).
static void reap_children(ui_widget *w)
{
    ui_widget *c = w->first;
    while (c != NULL) {
        ui_widget *next = c->next;
        if (c->dying) {
            unlink_child(c);
            free_tree(c);
        } else {
            reap_children(c);
        }
        c = next;
    }
}

void ui__reap(void)
{
    if (!ui_g.reap || ui_g.depth > 0)
        return;
    ui_g.reap = false;
    ui_widget **link = &ui_g.windows;
    while (*link != NULL) {
        ui_widget *root = *link;
        if (!root->dying) {
            reap_children(root);
            link = &root->win->next;
            continue;
        }
        *link = root->win->next;
        int id = root->win->id;
        free(root->win);
        root->win = NULL;
        free_tree(root);
        if (ui_g.connected && id != 0 && uib_window_destroy(id) < 0)
            ui__fail("ui_widget_destroy", errno, "window %d: the WM refused: %s", id,
                     strerror(errno));
    }
}

void ui__window_close_now(ui_widget *root, bool tell_wm)
{
    int id = root->win->id;
    if (id == 0)
        return;
    root->win->id = 0;   // the reap won't destroy it again
    if (tell_wm && ui_g.connected && uib_window_destroy(id) < 0)
        ui__fail("ui_widget_destroy", errno, "window %d: the WM refused: %s", id,
                 strerror(errno));
}

// ---- Geometry and state -----------------------------------------------------

void ui__place(ui_widget *w, int x, int y, int width, int height)
{
    ui_widget *root = ui__root(w);
    bool resized = width != w->w || height != w->h;
    if (ui_widget_visible(w))
        ui__invalidate_area(root, ui__clip_rect(w));
    w->x = x;
    w->y = y;
    w->w = width;
    w->h = height;
    if (ui_widget_visible(w))
        ui__invalidate_area(root, ui__clip_rect(w));
    if (resized) {
        ui_size s = { width, height };
        ui__send(w, UI_MSG_RESIZE, &s);
    }
}

int ui_widget_move(ui_widget *w, int x, int y, int width, int height)
{
    if (!ui__alive(w, "ui_widget_move"))
        return -1;
    if (w->parent == NULL)
        return ui__fail("ui_widget_move", EINVAL, "a window can't be moved by the program");
    if (width < 0 || height < 0)
        return ui__fail("ui_widget_move", EINVAL, "negative size %dx%d", width, height);
    w->auto_w = w->auto_h = false;
    ui__place(w, x, y, width, height);
    return 0;
}

void ui_widget_rect(ui_widget *w, int *x, int *y, int *width, int *height)
{
    bool ok = ui__valid(w, "ui_widget_rect");
    if (x != NULL)
        *x = ok ? w->x : 0;
    if (y != NULL)
        *y = ok ? w->y : 0;
    if (width != NULL)
        *width = ok ? w->w : 0;
    if (height != NULL)
        *height = ok ? w->h : 0;
}

ui_widget *ui_widget_parent(ui_widget *w)
{
    return ui__valid(w, "ui_widget_parent") ? w->parent : NULL;
}

ui_window *ui_widget_window(ui_widget *w)
{
    return ui__valid(w, "ui_widget_window") ? ui__root(w) : NULL;
}

bool ui_widget_enabled(ui_widget *w)
{
    if (!ui__valid(w, "ui_widget_enabled"))
        return false;
    for (; w != NULL; w = w->parent) {
        if (w->disabled)
            return false;
    }
    return true;
}

bool ui_widget_visible(ui_widget *w)
{
    if (!ui__valid(w, "ui_widget_visible"))
        return false;
    for (; w != NULL; w = w->parent) {
        if (w->hidden || w->dying)
            return false;
    }
    return true;
}

static void forget(ui_widget *w, void *ctx)
{
    (void)ctx;
    ui__forget(w);
}

static void send_enable(ui_widget *w, void *ctx)
{
    (void)ctx;
    if (w->dying)
        return;
    bool on = ui_widget_enabled(w);
    ui__send(w, UI_MSG_ENABLE, &on);
}

int ui_widget_enable(ui_widget *w, bool on)
{
    if (!ui__alive(w, "ui_widget_enable"))
        return -1;
    if (w->disabled == !on)
        return 0;
    w->disabled = !on;
    ui_widget *root = ui__root(w);
    if (!on && root->win->focus != NULL && ui__in_subtree(root->win->focus, w))
        ui__focus_fix(root);
    if (!on)
        ui__visit(w, forget, NULL);
    ui__visit(w, send_enable, NULL);
    ui_widget_invalidate(w);
    ui__reap();   // a popup of w's, closed above
    return 0;
}

int ui_widget_show(ui_widget *w, bool on)
{
    if (!ui__alive(w, "ui_widget_show"))
        return -1;
    if (w->parent == NULL)
        return ui__fail("ui_widget_show", EINVAL, "a window can't be hidden; destroy it");
    if (w->hidden == !on)
        return 0;
    ui_widget *root = ui__root(w);
    if (!on)
        ui__invalidate_behind(w);
    w->hidden = !on;
    if (on) {
        ui_widget_invalidate(w);
    } else {
        ui__visit(w, forget, NULL);
        ui__focus_fix(root);
        ui__reap();   // a popup of w's, closed above
    }
    return 0;
}

int ui_widget_set_flags(ui_widget *w, unsigned flags)
{
    if (!ui__alive(w, "ui_widget_set_flags"))
        return -1;
    if (flags & ~(unsigned)(UI_FOCUSABLE | UI_MNEMONIC))
        return ui__fail("ui_widget_set_flags", EINVAL, "unknown flags 0x%x", flags);
    w->flags = flags;
    ui__focus_fix(ui__root(w));
    return 0;
}

int ui_widget_set_tab_index(ui_widget *w, int n)
{
    if (!ui__alive(w, "ui_widget_set_tab_index"))
        return -1;
    w->tab_index = n;
    return 0;
}

int ui_widget_set_font(ui_widget *w, int slot)
{
    if (!ui__alive(w, "ui_widget_set_font"))
        return -1;
    int cw, ch;
    if (!ui__font_cell(slot, &cw, &ch))
        return ui__fail("ui_widget_set_font", EINVAL,
                        "font %d: neither a built-in font (0-4) nor loaded with ui_font_load", slot);
    // A transparent widget's old text sits on the parent's paint: repaint
    // behind it before (the old size) and after (a refit may move its edges).
    ui__invalidate_behind(w);
    w->font = slot;
    ui__refit(w);
    ui__invalidate_behind(w);
    return 0;
}

int ui_widget_capture(ui_widget *w)
{
    if (!ui__alive(w, "ui_widget_capture"))
        return -1;
    ui__root(w)->win->capture = w;
    return 0;
}

void ui_widget_set_user(ui_widget *w, void *user)
{
    if (ui__alive(w, "ui_widget_set_user"))
        w->user = user;
}

void *ui_widget_user(ui_widget *w)
{
    return ui__valid(w, "ui_widget_user") ? w->user : NULL;
}

// ---- Callbacks --------------------------------------------------------------

int ui_on(ui_widget *w, int event, ui_cb cb, void *user)
{
    if (!ui__alive(w, "ui_on"))
        return -1;
    for (int i = 0; i < w->nhandlers; i++) {
        if (w->handlers[i].event != event)
            continue;
        if (cb != NULL)
            w->handlers[i] = (ui_handler){ event, cb, user };
        else
            w->handlers[i] = w->handlers[--w->nhandlers];
        return 0;
    }
    if (cb == NULL)
        return 0;
    ui_handler *h = realloc(w->handlers, (size_t)(w->nhandlers + 1) * sizeof *h);
    if (h == NULL)
        return ui__fail("ui_on", ENOMEM, "out of memory");
    w->handlers = h;
    w->handlers[w->nhandlers++] = (ui_handler){ event, cb, user };
    return 0;
}

int ui_emit(ui_widget *w, int event, void *arg)
{
    if (!ui__valid(w, "ui_emit"))
        return -1;
    if (w->dying)
        return 0;
    for (int i = 0; i < w->nhandlers; i++) {
        if (w->handlers[i].event == event) {
            ui_handler h = w->handlers[i];
            ui_g.depth++;
            h.cb(w, event, arg, h.user);
            ui_g.depth--;
            return 1;
        }
    }
    return 0;
}
