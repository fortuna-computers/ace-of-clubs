// Popups (ui_internal.h): a floating window owned by a widget, for the
// drop-down's list. Private to the library. A window has at most one open
// popup; it closes itself when the WM says a press fell outside it or when
// its owner's window loses the keyboard, moves, is minimized or lost, or
// when the owner is hidden, disabled or destroyed. Keys and the mouse
// across the two windows are routed here and in ui_input.c.
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

ui_rect ui__screen_rect(ui_widget *w)
{
    ui_rect r = ui__abs_rect(w);
    ui_widget *root = ui__root(w);
    r.x += root->win->gx;
    r.y += root->win->gy;
    return r;
}

bool ui__screen_size(int *w, int *h)
{
    return uib_screen(w, h) == 0;
}

ui_widget *ui__popup_open(ui_widget *owner, int x, int y, int w, int h)
{
    ui_widget *root = ui__root(owner);
    if (root->win == NULL || w <= 0 || h <= 0) {
        ui__fail("ui_popup_open", EINVAL, "bad owner or size %dx%d", w, h);
        return NULL;
    }
    ui__popup_dismiss(root);   // one at a time
    ui_rect at = ui__screen_rect(owner);
    int sx = at.x + x, sy = at.y + y;
    int id = uib_popup_create(sx, sy, w, h, (uint8_t)ui_color(UI_COLOR_FACE));
    if (id < 0) {
        ui__fail("ui_popup_open", errno, "the WM refused a %dx%d popup at %d,%d: %s", w, h, sx, sy,
                 strerror(errno));
        return NULL;
    }
    ui_widget *p = ui__window_make(id, w, h);
    if (p == NULL) {
        uib_window_destroy(id);
        ui__fail("ui_popup_open", ENOMEM, "out of memory");
        return NULL;
    }
    p->win->gx = sx;
    p->win->gy = sy;
    p->win->keyboard = true;   // its widgets draw as focused though the WM never focuses it
    p->win->owner = owner;
    root->win->popup = p;
    return p;
}

// Break the link and destroy the popup (freed when no dispatch is running).
static void unlink_popup(ui_widget *p)
{
    ui_widget *owner = p->win->owner;
    if (owner != NULL) {
        ui_widget *root = ui__root(owner);
        if (root->win != NULL && root->win->popup == p)
            root->win->popup = NULL;
    }
    p->win->owner = NULL;
    ui__destroy_tree(p);
    // Off the card at once, as a dialog's window is: inside a callback (a
    // dialog run by a menu pick) the reap that would destroy it waits for
    // the outermost dispatch, and the dead popup stayed over the dialog (16.30).
    ui__window_close_now(p, true);
}

void ui__popup_close(ui_widget *p)
{
    if (!ui__alive(p, "ui_popup_close") || p->win == NULL)
        return;
    unlink_popup(p);
    ui__reap();
}

void ui__popup_dismiss(ui_widget *owner_root)
{
    if (owner_root->win == NULL || owner_root->win->popup == NULL)
        return;
    ui_widget *p = owner_root->win->popup;
    ui_widget *owner = p->win->owner;
    unlink_popup(p);
    if (owner != NULL && !owner->dying)
        ui__send(owner, UI_MSG_POPUP_CLOSED, NULL);
}

void ui__popup_outside(ui_widget *popup)
{
    if (popup->win != NULL && popup->win->owner != NULL)
        ui__popup_dismiss(ui__root(popup->win->owner));
}

// w is hidden, disabled or dying: its popup goes with it.
void ui__popup_forget(ui_widget *w)
{
    ui_widget *root = ui__root(w);
    if (root->win == NULL || root->win->popup == NULL || root->win->popup->win->owner != w)
        return;
    if (w->dying)
        unlink_popup(root->win->popup);   // no message to a dead owner
    else
        ui__popup_dismiss(root);
}

int ui__popup_key(ui_widget *owner_root, ui_key *k)
{
    ui_widget *p = owner_root->win->popup;
    ui_widget *owner = p->win->owner;
    for (ui_widget *w = p->win->focus; w != NULL && w != p; w = w->parent) {
        if (w->dying)
            return 1;
        if (ui_widget_enabled(w) && ui__send(w, UI_MSG_KEY_DOWN, k) == 1)
            return 1;
    }
    if (owner->dying || ui__send(owner, UI_MSG_KEY_DOWN, k) == 1)
        return 1;
    return owner_root->win->popup != NULL;   // still open: the key is dropped
}
