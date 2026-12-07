// The menu bar and the open menus (wm.h; task 9.1.1). The bar shows the
// focused window's menus (wm_menu.h); a drop-down and a submenu open below
// it. All three are popups of the WM's own (no frame, above the clients'
// windows, never focused): the bar is made at start and after kshell, the
// menus when they open, destroyed when they close. The rules (where things
// go, what a click or a key does) are wm_menu.c's; this file draws them,
// feeds them the card's events and sends MENU to the window's program.
#include "wm.h"

#include <string.h>

#define CHECK_MARK "\xE2\x9C\x93"      // U+2713
#define ARROW "\xE2\x96\xBA"           // U+25BA, CP437's 0x10

static uint16_t bar_id, drop_id, sub_id;
static wm_menu_state st = WM_MENU_CLOSED;
static uint16_t open_win;              // the window whose menus are open
static wm_menu_titles titles;          // the bar's, for the focused window's menus
static wm_menu_list drop, sub;         // the open menus' layouts
// The window a press focused while the menus were open: the card reports
// the focus change before the press, so the press still is the menus'.
static uint16_t focused_by_press;

static wm_menu_metrics metrics(void)
{
    const wm_theme *t = &wm_theme_now;
    return (wm_menu_metrics){ .font_w = wm_font_w(t->font), .font_h = wm_font_h(t->font),
                              .bar_h = wm_theme_bar_h(t), .row_h = wm_theme_row_h(t),
                              .shadow = wm_theme_shadow_w(t), .screen_w = wm_screen_now.width,
                              .screen_h = wm_screen_now.height };
}

// The menus the bar shows: the open ones, else the focused window's.
static win_t *shown_window(void)
{
    if (st.title >= 0)
        return win_find(open_win);
    return win_focused();
}

static const wm_menu *shown_menu(void)
{
    win_t *w = shown_window();
    return w != NULL ? w->menu : NULL;
}

// ---- Windows ---------------------------------------------------------------

static uint16_t create_popup(wm_rect r, uint8_t background)
{
    uint16_t id = win_new_id();
    if (id == 0) {
        wm_log("no window id left for the menu bar");
        return 0;
    }
    FcWindow fw = { .id = id, .x = r.x, .y = r.y, .w = r.w, .h = r.h, .background = background,
                    .flags = FC_WINDOW_POPUP | FC_WINDOW_MOTION };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);
    wm_cmd_flush(&c);
    return id;
}

static void destroy_popup(uint16_t *id)
{
    if (*id == 0)
        return;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, *id);
    wm_cmd_flush(&c);
    *id = 0;
}

bool bar_owns(uint16_t id)
{
    return id != 0 && (id == bar_id || id == drop_id || id == sub_id);
}

bool bar_is_open(void)
{
    return st.title >= 0;
}

// ---- Drawing ----------------------------------------------------------------

static void text(wm_cmd *c, int x, int y, uint8_t color, const char *s)
{
    WM_CMD(*c, fc_text, (int16_t)x, (int16_t)y, wm_theme_now.font, color, FC_TRANSPARENT, s,
           (uint16_t)strlen(s));
}

static void draw_bar(void)
{
    if (bar_id == 0)
        return;
    const wm_theme *t = &wm_theme_now;
    wm_menu_metrics mx = metrics();
    const wm_menu *m = shown_menu();
    wm_menu_bar_layout(m, &mx, &titles);
    int w = mx.screen_w, h = mx.bar_h;
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, bar_id, FC_PART_CLIENT);
    WM_CMD(c, fc_clear, t->bar);
    if (t->bevel != WM_THEME_NONE) {
        WM_CMD(c, fc_line, 0, 0, (int16_t)(w - 1), 0, t->bevel);
        WM_CMD(c, fc_line, 0, 0, 0, (int16_t)(h - 2), t->bevel);
    }
    WM_CMD(c, fc_line, 0, (int16_t)(h - 1), (int16_t)(w - 1), (int16_t)(h - 1), t->edge);
    for (int i = 0; i < titles.n; i++) {
        bool open = titles.item[i] == st.title;
        if (open)
            WM_CMD(c, fc_rect, titles.x[i], 1, (uint16_t)titles.w[i], (uint16_t)(h - 2),
                   t->highlight, true);
        text(&c, titles.x[i] + mx.font_w, 2, open ? t->highlight_text : t->bar_text,
             m->items[titles.item[i]].label);
        if (c.n > sizeof c.b - 128)
            wm_cmd_flush(&c);
    }
    wm_cmd_flush(&c);
}

// A drop-down or submenu, highlighting item (and mark, a parent whose
// submenu is open).
static void draw_list(uint16_t id, const wm_menu_list *l, int item, int mark)
{
    const wm_menu *m = shown_menu();
    if (id == 0 || m == NULL)
        return;
    const wm_theme *t = &wm_theme_now;
    wm_menu_metrics mx = metrics();
    int w = l->w, h = l->r.h - mx.shadow, s = mx.shadow;
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, id, FC_PART_CLIENT);
    WM_CMD(c, fc_clear, t->menu);
    WM_CMD(c, fc_rect, 0, 0, (uint16_t)w, (uint16_t)h, t->edge, false);
    if (t->bevel != WM_THEME_NONE) {
        WM_CMD(c, fc_line, 1, 1, (int16_t)(w - 2), 1, t->bevel);
        WM_CMD(c, fc_line, 1, 1, 1, (int16_t)(h - 2), t->bevel);
    }
    if (s > 0) {
        WM_CMD(c, fc_rect, (int16_t)s, (int16_t)h, (uint16_t)w, (uint16_t)s, t->shadow, true);
        WM_CMD(c, fc_rect, (int16_t)w, (int16_t)s, (uint16_t)s, (uint16_t)h, t->shadow, true);
        WM_CMD(c, fc_rect, (int16_t)w, 0, (uint16_t)s, (uint16_t)s, t->desktop, true);
        WM_CMD(c, fc_rect, 0, (int16_t)h, (uint16_t)s, (uint16_t)s, t->desktop, true);
    }
    for (int i = 0; i < l->n; i++) {
        const wm_menu_entry *e = &m->items[l->item[i]];
        int y = l->y[i];
        if (e->flags & WM_MENU_SEPARATOR) {
            WM_CMD(c, fc_line, 4, (int16_t)(y + l->h[i] / 2), (int16_t)(w - 5),
                   (int16_t)(y + l->h[i] / 2), t->menu_disabled);
            continue;
        }
        bool lit = l->item[i] == item || l->item[i] == mark;
        if (lit)
            WM_CMD(c, fc_rect, 2, (int16_t)y, (uint16_t)(w - 4), (uint16_t)l->h[i], t->highlight,
                   true);
        uint8_t color = e->disabled ? t->menu_disabled : lit ? t->highlight_text : t->menu_text;
        if (e->flags & WM_MENU_CHECKED)
            text(&c, 4, y + 1, color, CHECK_MARK);
        text(&c, l->label_x, y + 1, color, e->label);
        if (e->key != 0) {
            char keys[32];
            wm_menu_shortcut_text(e->mods, e->key, keys, sizeof keys);
            text(&c, l->shortcut_x, y + 1, color, keys);
        }
        if (e->has_children)
            text(&c, l->arrow_x, y + 1, color, ARROW);
        if (c.n > sizeof c.b - 160)
            wm_cmd_flush(&c);
    }
    wm_cmd_flush(&c);
}

static void draw_drop(void)
{
    draw_list(drop_id, &drop, st.item, st.sub);
}

static void draw_sub(void)
{
    draw_list(sub_id, &sub, st.sub_item, -1);
}

void bar_exposed(uint16_t id)
{
    if (id == bar_id)
        draw_bar();
    else if (id == drop_id)
        draw_drop();
    else if (id == sub_id)
        draw_sub();
}

// ---- State changes ------------------------------------------------------------

// Bring the windows in line with st, which was old.
static void apply(const wm_menu_state *old)
{
    const wm_menu *m = shown_menu();
    wm_menu_metrics mx = metrics();
    if (st.title != old->title) {
        destroy_popup(&sub_id);
        destroy_popup(&drop_id);
        if (st.title >= 0 && m != NULL) {
            wm_menu_bar_layout(m, &mx, &titles);
            wm_menu_drop_layout(m, &titles, st.title, &mx, &drop);
            drop_id = create_popup(drop.r, wm_theme_now.menu);   // its Exposes draw it
        }
        draw_bar();
    } else if (st.title < 0) {
        return;
    } else if (st.sub != old->sub) {
        destroy_popup(&sub_id);
        if (st.sub >= 0 && m != NULL) {
            wm_menu_sub_layout(m, &drop, st.sub, &mx, &sub);
            sub_id = create_popup(sub.r, wm_theme_now.menu);
        }
        draw_drop();
    } else {
        if (st.item != old->item)
            draw_drop();
        if (st.sub_item != old->sub_item)
            draw_sub();
    }
}

static void set_state(wm_menu_state now)
{
    wm_menu_state old = st;
    st = now;
    apply(&old);
}

void bar_close(void)
{
    if (st.title >= 0)
        set_state(WM_MENU_CLOSED);
}

static void send_menu(uint16_t window, uint16_t id)
{
    win_t *w = win_find(window);
    if (w == NULL)
        return;
    wm_debug("menu: window %u item %u picked", window, id);
    wm_msg msg = { .type = WM_MENU, .id = window, .menu_id = id };
    cli_send(w->owner, &msg);
}

// An answer from the rules: a pick goes to the program (the menus have
// closed already).
static void result(const wm_menu_state *old, wm_menu_out o, uint16_t window, const wm_menu *m)
{
    uint16_t id = o.pick >= 0 ? m->items[o.pick].id : 0;
    apply(old);
    if (o.pick >= 0)
        send_menu(window, id);
}

// ---- Input ---------------------------------------------------------------------

static bool origin(uint16_t id, int *x, int *y)
{
    if (id == bar_id) {
        *x = *y = 0;
    } else if (id == drop_id && drop_id != 0) {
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

void bar_mouse(const FcEvent *ev)
{
    int x, y;
    if (!origin(ev->window, &x, &y))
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
    if (st.title < 0 && kind != WM_MENU_PRESS)
        return;
    win_t *w = shown_window();
    if (w == NULL || w->menu == NULL) {
        bar_close();
        return;
    }
    if (st.title < 0)
        open_win = w->id;
    wm_menu_metrics mx = metrics();
    wm_menu_state old = st;
    wm_menu_out o = wm_menu_pointer(&st, w->menu, &mx, kind, x, y);
    result(&old, o, w->id, w->menu);
}

bool bar_press_outside(const FcEvent *ev)
{
    uint16_t pending = focused_by_press;
    focused_by_press = 0;
    bool press = ev->type == FC_EV_MOUSE_BUTTON && ev->pressed
                 && ev->mouse_button.button <= FC_BUTTON_MIDDLE;   // not the wheel
    if (!press)
        return false;
    if (st.title < 0)
        return pending != 0 && pending == ev->window;
    bar_close();
    return true;
}

bool bar_key(const FcEvent *ev)
{
    uint8_t hid = ev->key.hid;
    wm_menu_metrics mx = metrics();
    if (st.title >= 0) {
        win_t *w = win_find(open_win);
        if (w == NULL || w->menu == NULL) {
            bar_close();
            return true;
        }
        wm_menu_state old = st;
        wm_menu_out o = wm_menu_key(&st, w->menu, &mx, hid);
        result(&old, o, w->id, w->menu);
        return true;
    }
    win_t *w = win_focused();
    if (hid == WM_HID_F10) {   // the WM's key, with menus or not
        if (w != NULL && w->menu != NULL) {
            wm_menu_state old = st;
            open_win = w->id;
            if (wm_menu_open_keys(&st, w->menu, &mx))
                apply(&old);
        }
        return true;
    }
    if (w == NULL || w->menu == NULL)
        return false;
    bool disabled;
    int i = wm_menu_shortcut(w->menu, ev->modifiers, hid, ev->key.ch, &disabled);
    if (i < 0)
        return false;
    if (disabled)
        wm_debug("menu: window %u item %u's shortcut swallowed (disabled)", w->id,
                 w->menu->items[i].id);
    else
        send_menu(w->id, w->menu->items[i].id);
    return true;
}

// ---- What the bar follows ---------------------------------------------------

void bar_setup(void)
{
    st = WM_MENU_CLOSED;
    bar_id = drop_id = sub_id = 0;   // the card has none (start, or kshell emptied it)
    wm_menu_metrics mx = metrics();
    bar_id = create_popup((wm_rect){ 0, 0, (uint16_t)mx.screen_w, (uint16_t)mx.bar_h },
                          wm_theme_now.bar);
}

void bar_focus_changed(void)
{
    if (st.title >= 0)
        focused_by_press = wm_focus;
    bar_close();
    draw_bar();
}

void bar_menus_changing(const win_t *w)
{
    if (st.title >= 0 && open_win == w->id)
        bar_close();
}

void bar_menus_changed(const win_t *w)
{
    if (w == win_focused())
        draw_bar();
}

void bar_raise(void)
{
    if (st.title < 0)
        return;
    // No raise command: the open menus are made again, on top.
    destroy_popup(&sub_id);
    destroy_popup(&drop_id);
    drop_id = create_popup(drop.r, wm_theme_now.menu);
    if (st.sub >= 0)
        sub_id = create_popup(sub.r, wm_theme_now.menu);
}

void bar_theme_changed(void)
{
    bar_close();
    if (bar_id == 0)
        return;
    wm_menu_metrics mx = metrics();
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_background, bar_id, wm_theme_now.bar);
    WM_CMD(c, fc_configure_window, bar_id, 0, 0, (uint16_t)mx.screen_w, (uint16_t)mx.bar_h);
    wm_cmd_flush(&c);
    draw_bar();
}
