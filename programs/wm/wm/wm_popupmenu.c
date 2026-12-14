// A program's popup (context) menu (wm.h; task 9.2.9): MENU_POPUP's items,
// kept by wm_menu_popup_parse as a menu with a title of its own, shown as
// the bar's drop-down (and submenu) at a point and run by the same rules
// (wm_menu.c, in their popup mode). Its windows are popups of the WM's, as
// the bar's menus, which are never open at the same time. Every way it
// closes but its window's end sends MENU_POPUP_DONE to the window's program.
#include "wm.h"

static wm_menu *menu;                  // NULL: closed
static uint16_t menu_win;              // the window it was opened for
static wm_menu_state st = WM_MENU_CLOSED;
static uint16_t drop_id, sub_id;
static wm_menu_list drop, sub;         // the open lists' layouts

bool pmenu_owns(uint16_t id)
{
    return id != 0 && (id == drop_id || id == sub_id);
}

bool pmenu_is_open(void)
{
    return menu != NULL;
}

static void send_done(bool picked, uint16_t item)
{
    win_t *w = win_find(menu_win);
    if (w == NULL)
        return;
    wm_debug("popup menu: window %u %s %u", menu_win, picked ? "item picked" : "closed", item);
    wm_msg m = { .type = WM_MENU_POPUP_DONE, .id = menu_win,
                 .popup_done = { .picked = picked, .item = item } };
    cli_send(w->owner, &m);
}

// The windows gone and the state reset (no DONE).
static void forget(void)
{
    bar_destroy_popup(&sub_id);
    bar_destroy_popup(&drop_id);
    wm_menu_free(menu);
    menu = NULL;
    menu_win = 0;
    st = WM_MENU_CLOSED;
}

static void draw_drop(void)
{
    bar_draw_list(drop_id, menu, &drop, st.item, st.sub);
}

static void draw_sub(void)
{
    bar_draw_list(sub_id, menu, &sub, st.sub_item, -1);
}

// Bring the windows in line with st, which was old (still open).
static void apply(const wm_menu_state *old)
{
    wm_menu_metrics mx = bar_metrics();
    if (st.sub != old->sub) {
        bar_destroy_popup(&sub_id);
        if (st.sub >= 0) {
            wm_menu_sub_layout(menu, &drop, st.sub, &mx, &sub);
            sub_id = bar_create_popup(sub.r, wm_theme_now.menu);   // its Exposes draw it
        }
        draw_drop();
        return;
    }
    if (st.item != old->item)
        draw_drop();
    if (st.sub_item != old->sub_item)
        draw_sub();
}

// An answer from the rules: closed (picked or not), or the windows follow.
static void result(const wm_menu_state *old, wm_menu_out o)
{
    if (!o.closed) {
        apply(old);
        return;
    }
    bool picked = o.pick >= 0;
    uint16_t item = picked ? menu->items[o.pick].id : 0;
    send_done(picked, item);
    forget();
}

void pmenu_close(void)
{
    if (menu == NULL)
        return;
    send_done(false, 0);
    forget();
}

void pmenu_open(win_t *w, wm_menu *m, int x, int y)
{
    pmenu_close();
    bar_close();
    menu = m;
    menu_win = w->id;
    wm_menu_open_popup(&st, x, y);
    wm_menu_metrics mx = bar_metrics();
    wm_menu_popup_layout(menu, x, y, &mx, &drop);
    drop_id = bar_create_popup(drop.r, wm_theme_now.menu);
    if (drop_id == 0) {   // logged: closed at once
        pmenu_close();
        return;
    }
    wm_debug("popup menu: window %u, %d items at %d,%d", w->id, m->n - 1, drop.r.x, drop.r.y);
}

void pmenu_exposed(uint16_t id)
{
    if (id == drop_id)
        draw_drop();
    else if (id == sub_id)
        draw_sub();
}

static bool origin(uint16_t id, int *x, int *y)
{
    if (id == drop_id && drop_id != 0) {
        *x = drop.r.x;
        *y = drop.r.y;
    } else if (id == sub_id && sub_id != 0) {
        *x = sub.r.x;
        *y = sub.r.y;
    } else {
        return false;
    }
    return true;
}

void pmenu_to_screen(FcEvent *ev)
{
    int x, y;
    if (!origin(ev->window, &x, &y))
        return;
    if (ev->type == FC_EV_MOUSE_MOTION) {
        ev->mouse_motion.x = (int16_t)(ev->mouse_motion.x + x);
        ev->mouse_motion.y = (int16_t)(ev->mouse_motion.y + y);
    } else {
        ev->mouse_button.x = (int16_t)(ev->mouse_button.x + x);
        ev->mouse_button.y = (int16_t)(ev->mouse_button.y + y);
    }
    ev->window = 0;
    ev->part = FC_PART_CLIENT;
}

void pmenu_mouse(const FcEvent *ev)
{
    int x, y;
    if (menu == NULL || !origin(ev->window, &x, &y))
        return;
    wm_menu_pointer_kind kind;
    if (ev->type == FC_EV_MOUSE_MOTION) {
        kind = WM_MENU_MOTION;
        x += ev->mouse_motion.x;
        y += ev->mouse_motion.y;
    } else {
        if (ev->mouse_button.button > FC_BUTTON_MIDDLE)
            return;   // the wheel
        kind = ev->pressed ? WM_MENU_PRESS : WM_MENU_RELEASE;
        x += ev->mouse_button.x;
        y += ev->mouse_button.y;
    }
    wm_menu_metrics mx = bar_metrics();
    wm_menu_state old = st;
    wm_menu_out o = wm_menu_pointer(&st, menu, &mx, kind, x, y);
    result(&old, o);
}

bool pmenu_press_outside(const FcEvent *ev)
{
    bool press = ev->type == FC_EV_MOUSE_BUTTON && ev->pressed
                 && ev->mouse_button.button <= FC_BUTTON_MIDDLE;   // not the wheel
    if (menu == NULL || !press)
        return false;
    pmenu_close();
    return true;
}

bool pmenu_key(const FcEvent *ev)
{
    if (menu == NULL)
        return false;
    uint8_t hid = ev->key.hid;
    if (hid == WM_HID_F10 && !(ev->modifiers & WM_MOD_SHIFT)) {
        pmenu_close();
        return false;   // the bar's: it opens
    }
    wm_menu_metrics mx = bar_metrics();
    wm_menu_state old = st;
    wm_menu_out o = wm_menu_key(&st, menu, &mx, hid);
    result(&old, o);
    return true;
}

void pmenu_window_going(const win_t *w, bool destroyed)
{
    if (menu == NULL || w->id != menu_win)
        return;
    if (destroyed)
        forget();
    else
        pmenu_close();
}

void pmenu_raise(void)
{
    if (menu == NULL)
        return;
    // No raise command: the open lists are made again, on top.
    bar_destroy_popup(&sub_id);
    bar_destroy_popup(&drop_id);
    drop_id = bar_create_popup(drop.r, wm_theme_now.menu);
    if (st.sub >= 0)
        sub_id = bar_create_popup(sub.r, wm_theme_now.menu);
}

void pmenu_lost(void)
{
    drop_id = sub_id = 0;   // the card has none any more
    pmenu_close();
}
