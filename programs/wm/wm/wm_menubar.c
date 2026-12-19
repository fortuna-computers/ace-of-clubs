// The menu bar and the open menus (wm.h; tasks 9.1.1, 9.1.2, 9.1.3). The bar
// shows one menu (wm_menu.h): the WM's own titles (wm_barparts.c: the Start
// menu at the left, Windows, Wi-Fi and the clock at the right) joined with the focused
// window's menus, rebuilt when the focus or those menus change. A drop-down
// and a submenu open below it. All three are popups of the WM's own (no
// frame, above the clients' windows, never focused): the bar is made at
// start and after kshell, the menus when they open, destroyed when they
// close. The rules (where things go, what a click or a key does) are
// wm_menu.c's; this file draws them, feeds them the card's events, sends
// MENU to the window's program and hands the WM's items to wm_barparts.c.
#include "wm.h"

#include <string.h>
#include <time.h>

#define CHECK_MARK "\xE2\x9C\x93"      // U+2713
#define ARROW "\xE2\x96\xBA"           // U+25BA, CP437's 0x10

// The buttons right of the clock while a maximized window has the focus
// (task 9.20), left to right, each bar_h wide: the window's title bar.
enum { BUTTON_MINIMIZE, BUTTON_RESTORE, BUTTON_CLOSE, BUTTONS };

static uint16_t bar_id, drop_id, sub_id;
static int button_down = -1;           // the button held down (BUTTON_*), -1: none
static bool buttons_shown;             // the bar's last layout had them
static wm_menu_state st = WM_MENU_CLOSED;
static wm_menu *menu;                  // the bar's: the parts joined (NULL: no memory)
static int first[PARTS + 1];           // where each part starts in it
// Which view of the WM's own owns the open drop-down (in drop_id), if any.
static enum { VIEW_NONE, VIEW_CAL, VIEW_VOL } view;   // calendar (wm_calview.c), volume (wm_volview.c)
static uint16_t menu_win;              // the window whose menus are in it (0: none)
static bool wifi_stale;                // Wi-Fi changed while the menus were open
static wm_menu_titles titles;          // the bar's
static wm_menu_list drop, sub;         // the open menus' layouts
// The window a press focused while the menus were open: the card reports
// the focus change before the press, so the press still is the menus'.
static uint16_t focused_by_press;

wm_menu_metrics bar_metrics(void)
{
    const wm_theme *t = &wm_theme_now;
    wm_menu_metrics mx = { .font_w = wm_font_w(t->font), .font_h = wm_font_h(t->font),
                           .bar_h = wm_theme_bar_h(t), .row_h = wm_theme_row_h(t),
                           .shadow = wm_theme_shadow_w(t), .screen_w = wm_screen_now.width,
                           .screen_h = wm_screen_now.height };
    if (parts_menu(PART_START) != NULL)
        mx.left_w = parts_title_w(PART_START);
    for (int part = PART_WINDOWS; part <= PART_CLOCK; part++) {
        if (parts_menu(part) != NULL)
            mx.right_w[mx.right_n++] = parts_title_w(part);
    }
    mx.desks_w = parts_desks_w();
    if (win_focused_maximized() != NULL)
        mx.buttons_w = BUTTONS * mx.bar_h;
    return mx;
}

// Where the desktop cells start: left of the right titles.
static int desks_x(const wm_menu_metrics *mx)
{
    int x = mx->screen_w - mx->buttons_w - mx->desks_w;
    for (int k = 0; k < mx->right_n; k++)
        x -= mx->right_w[k];
    return x;
}

// Which button (BUTTON_*) holds bar point (x, y); -1: none.
static int button_at(const wm_menu_metrics *mx, int x, int y)
{
    int dx = x - (mx->screen_w - mx->buttons_w);
    if (mx->buttons_w == 0 || dx < 0 || y < 0 || y >= mx->bar_h || x >= mx->screen_w)
        return -1;
    return dx / mx->bar_h;
}

static void draw_buttons(wm_cmd *c, const wm_menu_metrics *mx, const wm_bar_colors *bc)
{
    static const int glyph[BUTTONS] = { WM_GLYPH_MINIMIZE, WM_GLYPH_RESTORE, WM_GLYPH_CLOSE };
    int h = mx->bar_h;
    for (int i = 0; i < BUTTONS; i++) {
        int x = mx->screen_w - mx->buttons_w + i * h;
        bool down = i == button_down;
        if (down)
            WM_CMD(*c, fc_rect, (int16_t)x, 1, (uint16_t)h, (uint16_t)(h - 2), bc->lit, true);
        wm_box_glyph(c, glyph[i], x + 4, 4, h - 8, down ? bc->lit_text : bc->text);
    }
}

// What a button does to the maximized window with the focus.
static void button_act(int button)
{
    win_t *w = win_focused_maximized();
    if (w == NULL)
        return;
    switch (button) {
    case BUTTON_MINIMIZE:
        win_set_state(w, WM_STATE_MINIMIZED);
        break;
    case BUTTON_RESTORE:
        win_set_state(w, WM_STATE_NORMAL);
        break;
    case BUTTON_CLOSE:
        win_close_asked(w);
        break;
    }
}

// Which part item is in.
static int part_of(int item)
{
    int part = 0;
    while (part + 1 < PARTS && item >= first[part + 1])
        part++;
    return part;
}

// Join the parts again, with the focused window's menus. Only while the
// menus are closed, or for a part at or after the open title's (the
// state's items keep their places).
static void rebuild(void)
{
    win_t *w = win_focused();
    const wm_menu *parts[PARTS] = { parts_menu(PART_START), w != NULL ? w->menu : NULL,
                                    parts_menu(PART_WINDOWS), parts_menu(PART_WIFI),
                                    parts_menu(PART_VOLUME), parts_menu(PART_CLOCK) };
    int at[PARTS + 1];
    wm_menu *m = wm_menu_join(parts, PARTS, at);
    if (m == NULL) {
        wm_log("no memory for the menu bar");
        return;
    }
    wm_menu_free(menu);
    menu = m;
    memcpy(first, at, sizeof first);
    menu_win = w != NULL ? w->id : 0;
}

// ---- Windows ---------------------------------------------------------------

// What the WM knows of each popup it made (16.28b): the back buffer (card
// 0x9B), asked for when the card's info answer says it fits, and the lit rows
// last drawn, so an unbuffered list repaints only the rows that changed.
#define BUFS_MAX 8
typedef struct {
    uint16_t id;      // 0: free
    uint16_t w, h;    // its size
    bool pending;     // the info answer has not come yet
    bool on;          // it has a back buffer: every draw is whole and ends with a swap
    bool valid;       // item and mark are on the screen
    int item, mark;   // the lit rows drawn last
} popup_buf;
static popup_buf bufs[BUFS_MAX];

static popup_buf *buf_of(uint16_t id)
{
    for (int i = 0; i < BUFS_MAX && id != 0; i++)
        if (bufs[i].id == id)
            return &bufs[i];
    return NULL;
}

bool bar_buffered(uint16_t id)
{
    popup_buf *b = buf_of(id);
    return b != NULL && b->on;
}

void bar_present(wm_cmd *c, uint16_t id)
{
    if (bar_buffered(id))
        WM_CMD(*c, fc_swap_window, id);
}

uint32_t bar_card_info(uint32_t avail, uint32_t largest)
{
    for (int i = 0; i < BUFS_MAX; i++) {
        popup_buf *b = &bufs[i];
        if (b->id == 0 || !b->pending)
            continue;
        b->pending = false;
        if (!wm_double_fits(avail, largest, b->w, b->h)) {
            wm_log("menu %u: no room for a back buffer (%ux%u, card has %u): drawing on screen",
                   b->id, b->w, b->h, (unsigned)avail);
            continue;
        }
        avail -= 2u * (uint32_t)(((b->w + 1u) / 2u) * b->h);
        wm_cmd c = { 0 };
        WM_CMD(c, fc_double_buffer, b->id, true);
        wm_cmd_flush(&c);
        b->on = true;
        wm_log("menu %u: back buffer on (%ux%u)", b->id, b->w, b->h);
    }
    return avail;
}

uint16_t bar_create_popup(wm_rect r, uint8_t background)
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
    popup_buf *b = NULL;
    for (int i = 0; i < BUFS_MAX && b == NULL; i++)
        if (bufs[i].id == 0)
            b = &bufs[i];
    if (b != NULL) {
        *b = (popup_buf){ .id = id, .w = r.w, .h = r.h, .pending = true };
        WM_CMD(c, fc_info);   // the answer decides the back buffer (bar_card_info)
    } else {
        wm_log("menu %u: no table slot for a back buffer", id);
    }
    wm_cmd_flush(&c);
    return id;
}

void bar_destroy_popup(uint16_t *id)
{
    if (*id == 0)
        return;
    popup_buf *b = buf_of(*id);
    if (b != NULL)
        *b = (popup_buf){ 0 };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, *id);
    wm_cmd_flush(&c);
    *id = 0;
}

bool bar_owns(uint16_t id)
{
    return id != 0 && (id == bar_id || id == drop_id || id == sub_id);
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
    wm_menu_metrics mx = bar_metrics();
    const wm_menu *m = menu;
    wm_menu_bar_layout(m, &mx, &titles);
    int w = mx.screen_w, h = mx.bar_h;
    buttons_shown = mx.buttons_w > 0;
    if (!buttons_shown)
        button_down = -1;
    wm_bar_colors bc = wm_theme_bar_colors(t, buttons_shown);
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, bar_id, FC_PART_CLIENT);
    WM_CMD(c, fc_clear, bc.fill);
    if (t->bevel != WM_THEME_NONE) {
        WM_CMD(c, fc_line, 0, 0, (int16_t)(w - 1), 0, t->bevel);
        WM_CMD(c, fc_line, 0, 0, 0, (int16_t)(h - 2), t->bevel);
    }
    WM_CMD(c, fc_line, 0, (int16_t)(h - 1), (int16_t)(w - 1), (int16_t)(h - 1), t->edge);
    parts_draw_desks(&c, desks_x(&mx), h, &bc);
    for (int i = 0; i < titles.n; i++) {
        bool open = titles.item[i] == st.title;
        int part = part_of(titles.item[i]);
        if (part != PART_PROGRAM) {
            parts_draw_title(&c, part, titles.x[i], titles.w[i], h, open, &bc);
            continue;
        }
        if (open)
            WM_CMD(c, fc_rect, titles.x[i], 1, (uint16_t)titles.w[i], (uint16_t)(h - 2),
                   bc.lit, true);
        text(&c, titles.x[i] + mx.font_w, 2, open ? bc.lit_text : bc.text,
             m->items[titles.item[i]].label);
        if (c.n > sizeof c.b - 128)
            wm_cmd_flush(&c);
    }
    if (buttons_shown)
        draw_buttons(&c, &mx, &bc);
    bar_present(&c, bar_id);
    wm_cmd_flush(&c);
}

void bar_draw_frame(wm_cmd *c, int w, int h)
{
    const wm_theme *t = &wm_theme_now;
    int s = wm_theme_shadow_w(t);
    WM_CMD(*c, fc_clear, t->menu);
    WM_CMD(*c, fc_rect, 0, 0, (uint16_t)w, (uint16_t)h, t->edge, false);
    if (t->bevel != WM_THEME_NONE) {
        WM_CMD(*c, fc_line, 1, 1, (int16_t)(w - 2), 1, t->bevel);
        WM_CMD(*c, fc_line, 1, 1, 1, (int16_t)(h - 2), t->bevel);
    }
    if (s > 0) {
        WM_CMD(*c, fc_rect, (int16_t)s, (int16_t)h, (uint16_t)w, (uint16_t)s, t->shadow, true);
        WM_CMD(*c, fc_rect, (int16_t)w, (int16_t)s, (uint16_t)s, (uint16_t)h, t->shadow, true);
        WM_CMD(*c, fc_rect, (int16_t)w, 0, (uint16_t)s, (uint16_t)s, t->desktop, true);
        WM_CMD(*c, fc_rect, 0, (int16_t)h, (uint16_t)s, (uint16_t)s, t->desktop, true);
    }
}

// One row of a list: the lit rectangle, then the texts. erase: the row was
// drawn before, so paint its background first (an unlit row's too).
static void draw_row(wm_cmd *c, const wm_menu *m, const wm_menu_list *l, int i, bool lit,
                     bool erase)
{
    const wm_theme *t = &wm_theme_now;
    const wm_menu_entry *e = &m->items[l->item[i]];
    int y = l->y[i], w = l->w;
    if (e->flags & WM_MENU_SEPARATOR) {
        WM_CMD(*c, fc_line, 4, (int16_t)(y + l->h[i] / 2), (int16_t)(w - 5),
               (int16_t)(y + l->h[i] / 2), t->menu_disabled);
        return;
    }
    if (lit || erase)
        WM_CMD(*c, fc_rect, 2, (int16_t)y, (uint16_t)(w - 4), (uint16_t)l->h[i],
               lit ? t->highlight : t->menu, true);
    uint8_t color = e->disabled ? t->menu_disabled : lit ? t->highlight_text : t->menu_text;
    if (e->flags & WM_MENU_CHECKED)
        text(c, 4, y + 1, color, CHECK_MARK);
    text(c, l->label_x, y + 1, color, e->label);
    if (e->key != 0) {
        char keys[32];
        wm_menu_shortcut_text(e->mods, e->key, keys, sizeof keys);
        text(c, l->shortcut_x, y + 1, color, keys);
    }
    if (e->has_children)
        text(c, l->arrow_x, y + 1, color, ARROW);
}

// Whole (frame and every row) in a buffered popup, on an Expose or the first
// time; otherwise only the rows whose lit state changed: the card draws
// straight to the screen, and a whole redraw starts with a blank frame.
void bar_draw_list(uint16_t id, const wm_menu *m, const wm_menu_list *l, int item, int mark)
{
    if (id == 0 || m == NULL)
        return;
    wm_menu_metrics mx = bar_metrics();
    popup_buf *b = buf_of(id);
    bool part = b != NULL && !b->on && b->valid;
    int old_item = part ? b->item : -1, old_mark = part ? b->mark : -1;
    if (b != NULL) {
        b->valid = true;
        b->item = item;
        b->mark = mark;
    }
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, id, FC_PART_CLIENT);
    if (!part)
        bar_draw_frame(&c, l->w, l->r.h - mx.shadow);
    for (int i = 0; i < l->n; i++) {
        bool lit = l->item[i] == item || l->item[i] == mark;
        bool was = l->item[i] == old_item || l->item[i] == old_mark;
        if (!part || lit != was)
            draw_row(&c, m, l, i, lit, part);
        if (c.n > sizeof c.b - 160)
            wm_cmd_flush(&c);
    }
    bar_present(&c, id);
    wm_cmd_flush(&c);
}

static void draw_drop(void)
{
    if (view == VIEW_CAL) {
        calview_draw(drop_id);
        return;
    }
    if (view == VIEW_VOL) {
        volview_draw(drop_id);
        return;
    }
    bar_draw_list(drop_id, menu, &drop, st.item, st.sub);
}

// After the volume view took an input: draw it again, and the bar's icon at
// once when the volume or speaker changed.
static void volume_follow(bool redraw)
{
    if (redraw)
        volview_draw(drop_id);
    if (volview_changed() && parts_volume_poll())
        draw_bar();
}

static void draw_sub(void)
{
    bar_draw_list(sub_id, menu, &sub, st.sub_item, -1);
}

void bar_exposed(uint16_t id)
{
    popup_buf *b = buf_of(id);
    if (b != NULL)
        b->valid = false;   // what is on the screen is unknown: draw it whole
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
    if (st.title >= 0 && old->title < 0)
        pmenu_close();   // one open menu at a time: the bar's or a popup menu
    if (st.title != old->title && st.title >= 0 && part_of(st.title) != PART_PROGRAM) {
        // Read when it opens: start.menu's edits, the time, the Wi-Fi status.
        parts_refresh(part_of(st.title));
        rebuild();
    } else if (st.title < 0 && old->title >= 0 && wifi_stale) {
        wifi_stale = false;
        parts_refresh(PART_WIFI);
        rebuild();
    }
    const wm_menu *m = menu;
    wm_menu_metrics mx = bar_metrics();
    if (st.title != old->title) {
        bar_destroy_popup(&sub_id);
        bar_destroy_popup(&drop_id);
        view = VIEW_NONE;
        if (st.title >= 0 && part_of(st.title) == PART_CLOCK && wm_clock_is_set(time(NULL)))
            view = VIEW_CAL;
        else if (st.title >= 0 && part_of(st.title) == PART_VOLUME)
            view = VIEW_VOL;
        if (st.title >= 0 && m != NULL) {
            wm_menu_bar_layout(m, &mx, &titles);
            wm_menu_drop_layout(m, &titles, st.title, &mx, &drop);
            if (view != VIEW_NONE) {   // the placeholder list's layout stands in for the rules; the rectangle is the view's
                int x = 0;
                for (int i = 0; i < titles.n; i++) {
                    if (titles.item[i] == st.title)
                        x = titles.x[i];
                }
                drop.r = view == VIEW_CAL ? calview_open(x, &mx) : volview_open(x, &mx);
            }
            drop_id = bar_create_popup(drop.r, wm_theme_now.menu);   // its Exposes draw it
        }
        draw_bar();
    } else if (st.title < 0) {
        return;
    } else if (st.sub != old->sub) {
        bar_destroy_popup(&sub_id);
        if (st.sub >= 0 && m != NULL) {
            wm_menu_sub_layout(m, &drop, st.sub, &mx, &sub);
            sub_id = bar_create_popup(sub.r, wm_theme_now.menu);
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

void bar_close_why(const char *why)
{
    if (st.title >= 0) {
        wm_debug("bar: closed by %s (title %d)", why, st.title);
        set_state(WM_MENU_CLOSED);
    }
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

// An answer from the rules: a pick goes to the program, or to the WM's
// part (the menus have closed already).
static void result(const wm_menu_state *old, wm_menu_out o)
{
    uint16_t id = o.pick >= 0 ? menu->items[o.pick].id : 0;
    int part = o.pick >= 0 ? part_of(o.pick) : -1;
    uint16_t window = menu_win;
    apply(old);
    if (part == PART_PROGRAM)
        send_menu(window, id);
    else if (part >= 0)
        parts_pick(part, id);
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
    if (ev->window == bar_id && buttons_shown) {   // a maximized window's buttons: not menu titles
        wm_menu_metrics bm = bar_metrics();
        int b = button_at(&bm, x, y);
        if (kind == WM_MENU_PRESS && b >= 0) {
            bar_close();
            button_down = b;
            draw_bar();
            return;
        }
        if (button_down >= 0 && kind != WM_MENU_MOTION) {   // the release acts inside the button
            int down = button_down;
            button_down = -1;
            if (kind == WM_MENU_RELEASE && b == down)
                button_act(down);
            else
                draw_bar();
            return;
        }
        if (button_down >= 0)
            return;
    }
    if (ev->window == bar_id && kind == WM_MENU_PRESS && ev->mouse_button.double_click
        && st.title < 0 && win_focused_maximized() != NULL) {   // a double click on the empty bar restores
        wm_menu_metrics em = bar_metrics();
        wm_menu_titles t;
        wm_menu_bar_layout(menu, &em, &t);
        bool empty = y >= 0 && y < em.bar_h && x >= 0 && x < em.screen_w
                     && !(x >= desks_x(&em) && x < desks_x(&em) + em.desks_w)
                     && button_at(&em, x, y) < 0;
        for (int i = 0; empty && i < t.n; i++)
            empty = !(x >= t.x[i] && x < t.x[i] + t.w[i]);
        if (empty) {
            button_act(BUTTON_RESTORE);
            return;
        }
    }
    if (ev->window == bar_id && kind == WM_MENU_PRESS) {   // the desktop cells: not menu titles
        wm_menu_metrics dm = bar_metrics();
        int d = x >= desks_x(&dm) && y < dm.bar_h ? parts_desk_at(x - desks_x(&dm)) : -1;
        if (d >= 0) {
            desk_switch(d);
            return;
        }
    }
    if ((st.title < 0 && kind != WM_MENU_PRESS) || menu == NULL)
        return;
    if (view == VIEW_CAL && ev->window == drop_id) {   // the calendar's: only its buttons act
        if (kind == WM_MENU_PRESS && calview_click(x - drop.r.x, y - drop.r.y))
            calview_draw(drop_id);
        return;
    }
    if (view == VIEW_VOL && ev->window == drop_id) {   // the volume's: slider and Speaker
        int vx = x - drop.r.x, vy = y - drop.r.y;
        bool redraw = false;
        if (kind == WM_MENU_PRESS)
            redraw = volview_press(vx, vy);
        else if (kind == WM_MENU_MOTION)
            redraw = volview_motion(vx, vy, ev->mouse_motion.buttons);
        else
            redraw = volview_release();
        volume_follow(redraw);
        return;
    }
    wm_menu_metrics mx = bar_metrics();
    wm_menu_state old = st;
    wm_menu_out o = wm_menu_pointer(&st, menu, &mx, kind, x, y);
    wm_debug("bar: win %u kind %d at %d,%d: title %d -> %d, item %d -> %d, held %d, fresh %d", ev->window,
             (int)kind, x, y, old.title, st.title, old.item, st.item, st.held, st.fresh);
    result(&old, o);
}

bool bar_press_outside(const FcEvent *ev)
{
    uint16_t pending = focused_by_press;
    focused_by_press = 0;
    bool press = ev->type == FC_EV_MOUSE_BUTTON && ev->pressed
                 && ev->mouse_button.button <= FC_BUTTON_MIDDLE;   // not the wheel
    if (!press)
        return false;
    wm_debug("bar: press outside? win %u, menus %s, pending %u", ev->window,
             st.title >= 0 ? "open" : "closed", pending);
    if (st.title < 0)
        return pending != 0 && pending == ev->window;
    bar_close();
    return true;
}

bool bar_key(const FcEvent *ev)
{
    uint8_t hid = ev->key.hid;
    wm_menu_metrics mx = bar_metrics();
    if (st.title >= 0) {
        if (menu == NULL) {
            bar_close();
            return true;
        }
        if (view == VIEW_CAL && hid != WM_HID_ESC && hid != WM_HID_F10) {
            // Left/Right/Home act on the calendar; every other key is swallowed.
            if (calview_key(hid))
                calview_draw(drop_id);
            return true;
        }
        if (view == VIEW_VOL && hid != WM_HID_ESC && hid != WM_HID_F10) {
            // The slider's and Speaker's keys; every other key is swallowed.
            volume_follow(volview_key(hid));
            return true;
        }
        wm_menu_state old = st;
        wm_menu_out o = wm_menu_key(&st, menu, &mx, hid);
        result(&old, o);
        return true;
    }
    win_t *w = win_focused();
    // F10 is the WM's key: the program's first title, else Start. Shift+F10
    // is the program's (its context menu, task 9.2.9).
    if (hid == WM_HID_F10 && !(ev->modifiers & WM_MOD_SHIFT)) {
        if (menu != NULL && menu->n > 0) {
            wm_menu_state old = st;
            bool program = w != NULL && w->menu != NULL && w->id == menu_win;
            wm_menu_open_title_keys(&st, menu, program ? first[PART_PROGRAM] : 0);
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
    view = VIEW_NONE;
    bar_id = drop_id = sub_id = 0;   // the card has none (start, or kshell emptied it)
    memset(bufs, 0, sizeof bufs);
    parts_setup();
    rebuild();
    wm_menu_metrics mx = bar_metrics();
    bar_id = bar_create_popup((wm_rect){ 0, 0, (uint16_t)mx.screen_w, (uint16_t)mx.bar_h },
                          wm_theme_now.bar);
}

void bar_focus_changed(void)
{
    if (st.title >= 0)
        focused_by_press = wm_focus;
    bar_close();
    rebuild();
    draw_bar();
}

void bar_state_changed(void)
{
    if ((win_focused_maximized() != NULL) == buttons_shown)
        return;
    bar_close();
    draw_bar();
}

void bar_desks_changed(void)
{
    draw_bar();
}

void bar_windows_changed(void)
{
    if (parts_windows_stale())
        draw_bar();
}

void bar_menus_changing(const win_t *w)
{
    if (st.title >= 0 && menu_win == w->id)
        bar_close();
}

void bar_menus_changed(const win_t *w)
{
    if (w == win_focused()) {
        rebuild();
        draw_bar();
    }
}

int bar_timeout(void)
{
    int ms = parts_timeout();
    if (view == VIEW_CAL) {   // the calendar's time line: the next whole second
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        int next = 1000 - (int)(now.tv_nsec / 1000000L);
        ms = next < ms ? next : ms;
    }
    return ms;
}

void bar_tick(void)
{
    bool wifi;
    bool redraw = parts_tick(&wifi);
    if (wifi && st.title >= 0) {
        wifi_stale = true;   // rebuilt when the menus close
    } else if (wifi) {
        parts_refresh(PART_WIFI);
        rebuild();
    }
    if (redraw || wifi)
        draw_bar();
    if (view == VIEW_CAL)
        calview_tick(drop_id);
}

void bar_raise(void)
{
    if (st.title < 0)
        return;
    // No raise command: the open menus are made again, on top.
    bar_destroy_popup(&sub_id);
    bar_destroy_popup(&drop_id);
    drop_id = bar_create_popup(drop.r, wm_theme_now.menu);
    if (st.sub >= 0)
        sub_id = bar_create_popup(sub.r, wm_theme_now.menu);
}

void bar_theme_changed(void)
{
    bar_close();
    parts_setup();   // [wm] clock_format, and the card image again
    rebuild();
    if (bar_id == 0)
        return;
    wm_menu_metrics mx = bar_metrics();
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_background, bar_id, wm_theme_now.bar);
    WM_CMD(c, fc_configure_window, bar_id, 0, 0, (uint16_t)mx.screen_w, (uint16_t)mx.bar_h);
    wm_cmd_flush(&c);
    draw_bar();
}
