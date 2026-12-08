// Context menus (ui.h, task 9.2.9): UI_MSG_CONTEXT's bubbling, and popup
// menus, which the WM draws and runs. A pick goes to the widget's proc
// first (UI_MSG_MENU, task 9.2.13), then to the program (UI_MENU). The library remembers which widget
// asked for each popup menu until the WM answers (MENU_POPUP_DONE, or an
// ERROR when it refused it); answers come in the order of the requests, per
// window, so the oldest entry of the answer's window is the one it is for.
#include "ui_internal.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define PENDING_MAX 8   // popup menus asked for and not answered yet

typedef struct {
    int window;          // the WM window the request went to; 0: a free entry
    ui_widget *w;        // compared, never followed until found alive in that window
    unsigned serial;     // tells a new widget at the same address apart
    unsigned root;       // its window's serial: a new window with the same id isn't it
    unsigned order;      // the oldest first
} pending;

static pending table[PENDING_MAX];
static unsigned orders;

void ui__context(ui_widget *w, int x, int y, bool keyboard)
{
    ui_rect r = ui__abs_rect(w);
    int wx = r.x + x, wy = r.y + y;   // window coordinates
    for (; w != NULL; w = w->parent) {
        if (w->dying)
            return;
        if (!ui_widget_enabled(w))
            continue;
        r = ui__abs_rect(w);
        ui_context c = { .x = wx - r.x, .y = wy - r.y, .keyboard = keyboard };
        if (ui__send(w, UI_MSG_CONTEXT, &c) == 1)
            return;
        wx = c.x + r.x;   // a proc may have moved the point (a list box's row)
        wy = c.y + r.y;
    }
}

// Entries whose window is gone: the WM sends nothing for them.
static void purge(void)
{
    for (int i = 0; i < PENDING_MAX; i++) {
        if (table[i].window == 0)
            continue;
        ui_widget *root = ui__window_by_id(table[i].window);
        if (root == NULL || root->serial != table[i].root)
            table[i] = (pending){ 0 };
    }
}

int ui_popup_menu(ui_widget *w, int x, int y, const wm_menu_item *items, size_t n)
{
    if (!ui__alive(w, "ui_popup_menu"))
        return -1;
    if (items == NULL || n == 0)
        return ui__fail("ui_popup_menu", EINVAL, "no items");
    purge();
    pending *slot = NULL;
    for (int i = 0; i < PENDING_MAX && slot == NULL; i++) {
        if (table[i].window == 0)
            slot = &table[i];
    }
    if (slot == NULL)
        return ui__fail("ui_popup_menu", EBUSY, "%d popup menus wait for the WM's answer",
                        PENDING_MAX);
    ui_widget *root = ui__root(w);
    ui_rect r = ui__abs_rect(w);
    int cx = r.x + x, cy = r.y + y;
    if (uib_menu_popup(root->win->id, cx, cy, items, n) < 0)
        return ui__fail("ui_popup_menu", errno, "window %d, %zu items at %d,%d: %s",
                        root->win->id, n, cx, cy, strerror(errno));
    *slot = (pending){ .window = root->win->id, .w = w, .serial = w->serial,
                       .root = root->serial, .order = ++orders };
    return 0;
}

// The oldest entry for window, or NULL.
static pending *oldest(int window)
{
    pending *p = NULL;
    for (int i = 0; i < PENDING_MAX; i++) {
        if (table[i].window == window && (p == NULL || table[i].order < p->order))
            p = &table[i];
    }
    return p;
}

typedef struct {
    ui_widget *want;
    bool found;
} search;

static void find_visit(ui_widget *w, void *ctx)
{
    search *s = ctx;
    s->found |= w == s->want;
}

// The entry's widget, when it is still alive in its window; NULL otherwise.
static ui_widget *target(const pending *p)
{
    ui_widget *root = ui__window_by_id(p->window);
    if (root == NULL)
        return NULL;
    search s = { .want = p->w };
    ui__visit(root, find_visit, &s);
    if (!s.found || p->w->dying || p->w->serial != p->serial)
        return NULL;
    return p->w;
}

void ui__menu_done(const wm_event *ev)
{
    int window = ev->popup_done.window;
    purge();
    pending *p = oldest(window);
    if (p == NULL) {
        fprintf(stderr, "ui: popup menu answer for window %d: nobody asked\n", window);
        return;
    }
    ui_widget *w = target(p);
    *p = (pending){ 0 };
    if (w == NULL) {
        // The library has no debug level: a plain line (rare: destroyed while open).
        fprintf(stderr, "ui: popup menu of window %d closed: its widget is gone\n", window);
        return;
    }
    // The proc first (the text widgets' built-in menu), then the program.
    if (ev->popup_done.picked) {
        int id = ev->popup_done.id;
        if (ui__send(w, UI_MSG_MENU, &id) == 0)
            ui_emit(w, UI_MENU, &id);
    }
    if (!w->dying)
        ui__send(w, UI_MSG_MENU_CLOSED, NULL);
    ui_emit(w, UI_MENU_CLOSED, NULL);
}

void ui__menu_refused(int window)
{
    purge();
    pending *p = oldest(window);
    if (p != NULL)
        *p = (pending){ 0 };
}

void ui__menu_reset(void)
{
    memset(table, 0, sizeof table);
}
