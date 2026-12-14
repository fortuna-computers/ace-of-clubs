// The Alt+Tab switcher (wm.h; task 9.1.3): while Alt is held, a box of the
// WM's in the middle of the screen lists the normal windows, most recently
// used first, the chosen one highlighted; releasing Alt restores, raises and
// focuses it. The keys' rules are wm_states.c's (wm_switch_key). The box is
// a popup like the bar's menus and takes one of their places in the WM's
// window budget: an open menu closes first.
#include "wm.h"

#include <string.h>

#define PAD 4                          // around the rows

static wm_switch sw;
static uint16_t box_id;
static wm_rect box;                    // shadow included
static int box_w;                      // without the shadow

bool switcher_owns(uint16_t id)
{
    return id != 0 && id == box_id;
}

static int rows(void)
{
    return sw.n < WM_SWITCH_ROWS ? sw.n : WM_SWITCH_ROWS;
}

static void draw(void)
{
    if (box_id == 0)
        return;
    const wm_theme *t = &wm_theme_now;
    int s = wm_theme_shadow_w(t), row_h = wm_theme_row_h(t);
    int w = box_w, h = box.h - s;
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, box_id, FC_PART_CLIENT);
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
    for (int r = 0; r < rows(); r++) {
        int i = sw.top + r, y = PAD + r * row_h;
        bool lit = i == sw.choice;
        if (lit)
            WM_CMD(c, fc_rect, 2, (int16_t)y, (uint16_t)(w - 4), (uint16_t)row_h, t->highlight, true);
        win_t *win = win_find(sw.ids[i]);
        if (win == NULL)
            continue;   // gone meanwhile: an empty row
        char label[WM_MENU_LABEL_MAX + 1];
        win_label(win, label, sizeof label);
        WM_CMD(c, fc_text, 2 * PAD, (int16_t)(y + 1), t->font,
               lit ? t->highlight_text : t->menu_text, FC_TRANSPARENT, label,
               (uint16_t)strlen(label));
    }
    wm_cmd_flush(&c);
}

static void open_box(void)
{
    bar_close();   // its menus' places in the window budget
    pmenu_close();
    const wm_theme *t = &wm_theme_now;
    int font_w = wm_font_w(t->font), s = wm_theme_shadow_w(t);
    int chars = 16;
    for (int i = 0; i < sw.n; i++) {
        win_t *win = win_find(sw.ids[i]);
        char label[WM_MENU_LABEL_MAX + 1];
        if (win == NULL)
            continue;
        win_label(win, label, sizeof label);
        int n = wm_menu_chars(label);
        chars = n > chars ? n : chars;
    }
    box_w = chars * font_w + 4 * PAD;
    int h = rows() * wm_theme_row_h(t) + 2 * PAD;
    box = (wm_rect){ (int16_t)((wm_screen_now.width - box_w) / 2),
                     (int16_t)((wm_screen_now.height - h) / 2), (uint16_t)(box_w + s),
                     (uint16_t)(h + s) };
    box_id = win_new_id();
    if (box_id == 0) {
        wm_log("no window id left for the switcher");
        return;
    }
    FcWindow fw = { .id = box_id, .x = box.x, .y = box.y, .w = box.w, .h = box.h,
                    .background = t->menu, .flags = FC_WINDOW_POPUP };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);   // its Expose draws it
    wm_cmd_flush(&c);
}

static void close_box(void)
{
    if (box_id == 0)
        return;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, box_id);
    wm_cmd_flush(&c);
    box_id = 0;
}

bool switcher_key(const FcEvent *ev)
{
    const wm_mru *all = wins_mru();
    wm_mru here = { 0 };   // this desktop's windows only
    for (int i = 0; i < all->n; i++) {
        win_t *w = win_find(all->ids[i]);
        if (w != NULL && !win_hidden(w))
            here.ids[here.n++] = all->ids[i];
    }
    const wm_mru *m = &here;
    win_t *f = wm_focus != 0 ? win_find(wm_focus) : NULL;   // a dialog: its root is listed
    switch (wm_switch_key(&sw, ev, m->ids, m->n, f != NULL ? win_root(f)->id : wm_focus)) {
    case WM_SWITCH_PASS:
        return false;
    case WM_SWITCH_TAKEN:
        return true;
    case WM_SWITCH_OPENED:
        wm_debug("switcher: %d windows", sw.n);
        open_box();
        return true;
    case WM_SWITCH_MOVED:
        draw();
        return true;
    case WM_SWITCH_CANCELLED:
        close_box();
        return true;
    case WM_SWITCH_CHOSEN: {
        close_box();
        win_t *w = win_find(sw.ids[sw.choice]);
        wm_debug("switcher: window %u chosen", sw.ids[sw.choice]);
        if (w != NULL)
            win_activate(w);
        return ev->pressed;   // the Alt release goes on to its window
    }
    }
    return false;
}

void switcher_exposed(uint16_t id)
{
    if (switcher_owns(id))
        draw();
}

void switcher_close(void)
{
    wm_switch_cancel(&sw);
    close_box();
}

void switcher_lost(void)
{
    wm_switch_cancel(&sw);
    box_id = 0;
}
