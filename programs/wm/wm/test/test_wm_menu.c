// Host unit tests for the window manager's theme (wm_theme.c) and menus
// (wm_menu.c): checks, layout, shortcuts and navigation. Run with
// `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wm_menu.h"
#include "wm_route.h"
#include "wm_theme.h"

// ---- Theme ---------------------------------------------------------------

typedef struct {
    const char *key, *value;
} pair;

// Keys in the table are "section.key".
static bool table_get(void *ctx, const char *section, const char *key, char *buf, size_t size)
{
    char name[64];
    snprintf(name, sizeof name, "%s.%s", section, key);
    for (const pair *p = ctx; p->key != NULL; p++) {
        if (strcmp(p->key, name) == 0) {
            snprintf(buf, size, "%s", p->value);
            return true;
        }
    }
    return false;
}

static void test_theme_defaults(void)
{
    pair none[] = { { NULL, NULL } };
    wm_theme t;
    char errors[256];
    assert(wm_theme_load(table_get, none, &t, errors, sizeof errors) == 0 && errors[0] == '\0');
    assert(t.desktop == 2 && t.desktop_pattern == WM_PATTERN_DOTS && t.desktop_pattern_color == 4);
    assert(t.font == 0 && t.bar == 15 && t.bar_text == 0);
    assert(t.menu == 15 && t.menu_text == 0 && t.menu_disabled == 5);
    assert(t.highlight == 3 && t.highlight_text == 15 && t.edge == 0);
    assert(t.bevel == 5 && t.shadow == 0);
    assert(t.title == 15 && t.title_text == 0 && t.title_focused == 3 && t.title_focused_text == 15);
    assert(wm_theme_bar_h(&t) == 18 && wm_theme_row_h(&t) == 16 && wm_theme_shadow_w(&t) == 2);
    assert(t.ui_face == 15 && t.ui_text == 0 && t.ui_bevel_dark == 0 && t.ui_field == 15);
    assert(t.ui_field_text == 0 && t.ui_focus == 0);
}

static void test_theme_values(void)
{
    pair good[] = {
        { "wm.desktop", "0" }, { "wm.desktop_pattern", "checker" }, { "wm.desktop_pattern_color", "15" },
        { "wm.font", "2" }, { "wm.bar", "1" }, { "wm.bar_text", "2" }, { "wm.menu", "3" },
        { "wm.menu_text", "4" }, { "wm.menu_disabled", "6" }, { "wm.highlight", "7" },
        { "wm.highlight_text", "8" }, { "wm.edge", "9" }, { "wm.bevel", "none" }, { "wm.shadow", "none" },
        { "wm.title", "10" }, { "wm.title_text", "11" }, { "wm.title_focused", "12" },
        { "wm.title_focused_text", "13" }, { "wm.unknown_key", "whatever" }, { NULL, NULL },
    };
    wm_theme t;
    char errors[256];
    assert(wm_theme_load(table_get, good, &t, errors, sizeof errors) == 0);
    assert(t.desktop == 0 && t.desktop_pattern == WM_PATTERN_CHECKER && t.desktop_pattern_color == 15);
    assert(t.font == 2 && t.bar == 1 && t.bar_text == 2 && t.menu == 3 && t.menu_text == 4);
    assert(t.menu_disabled == 6 && t.highlight == 7 && t.highlight_text == 8 && t.edge == 9);
    assert(t.bevel == WM_THEME_NONE && t.shadow == WM_THEME_NONE);
    assert(t.title == 10 && t.title_text == 11 && t.title_focused == 12 && t.title_focused_text == 13);
    assert(wm_theme_bar_h(&t) == 20 && wm_theme_shadow_w(&t) == 0);
    // A font shorter than the title boxes (art sheet, 10 px + 4 px around): the bar grows to fit them.
    t.font = 4;
    assert(wm_theme_bar_h(&t) == 18 && wm_font_h(4) + 4 < 18);

    pair pattern_none[] = { { "wm.desktop_pattern", "none" }, { "wm.bevel", "7" }, { NULL, NULL } };
    assert(wm_theme_load(table_get, pattern_none, &t, errors, sizeof errors) == 0);
    assert(t.desktop_pattern == WM_PATTERN_NONE && t.bevel == 7);
}

// The menu bar's colours (task 9.27): maximized uses the focused title bar's.
static void test_theme_bar_colors(void)
{
    pair none[] = { { NULL, NULL } };
    wm_theme t;
    char errors[256];
    assert(wm_theme_load(table_get, none, &t, errors, sizeof errors) == 0);
    wm_bar_colors n = wm_theme_bar_colors(&t, false), m = wm_theme_bar_colors(&t, true);
    assert(n.fill == 15 && n.text == 0 && n.lit == 3 && n.lit_text == 15);
    assert(m.fill == 3 && m.text == 15 && m.lit == 15 && m.lit_text == 0);

    pair custom[] = {
        { "wm.bar", "1" }, { "wm.bar_text", "2" }, { "wm.highlight", "3" }, { "wm.highlight_text", "4" },
        { "wm.menu", "5" }, { "wm.menu_text", "6" }, { "wm.title", "7" }, { "wm.title_text", "8" },
        { "wm.title_focused", "9" }, { "wm.title_focused_text", "10" }, { NULL, NULL },
    };
    assert(wm_theme_load(table_get, custom, &t, errors, sizeof errors) == 0);
    n = wm_theme_bar_colors(&t, false);
    m = wm_theme_bar_colors(&t, true);
    assert(n.fill == 1 && n.text == 2 && n.lit == 3 && n.lit_text == 4);
    assert(m.fill == 9 && m.text == 10 && m.lit == 5 && m.lit_text == 6);
}

static void test_theme_bad_values(void)
{
    pair bad[] = {
        { "wm.desktop", "99" }, { "wm.font", "9" }, { "wm.bevel", "maybe" }, { "wm.title", "none" },
        { "wm.desktop_pattern", "stripes" }, { "wm.edge", "-1" }, { "wm.bar", "3x" }, { NULL, NULL },
    };
    wm_theme t;
    char errors[1024];
    assert(wm_theme_load(table_get, bad, &t, errors, sizeof errors) == 7);
    assert(t.desktop == 2 && t.font == 0 && t.bevel == 5 && t.title == 15);
    assert(t.desktop_pattern == WM_PATTERN_DOTS && t.edge == 0 && t.bar == 15);
    assert(strstr(errors, "wm.desktop = 99: not a color 0-15; default 2 used\n") != NULL);
    assert(strstr(errors, "wm.font = 9: not a font 0-4; default 0 used\n") != NULL);
    assert(strstr(errors, "wm.bevel = maybe: not a color 0-15 or none; default 5 used\n") != NULL);
    assert(strstr(errors, "wm.title = none: not a color 0-15; default 15 used\n") != NULL);
    assert(strstr(errors, "wm.desktop_pattern = stripes: not none, dots or checker") != NULL);
    assert(strstr(errors, "wm.edge = -1:") != NULL && strstr(errors, "wm.bar = 3x:") != NULL);

    char small[8];   // cut, still a string
    assert(wm_theme_load(table_get, bad, &t, small, sizeof small) == 7 && strlen(small) == 7);
}

// The [ui] keys (task 9.2.1): read like [wm]'s, in their own section.
static void test_theme_ui_keys(void)
{
    pair good[] = {
        { "ui.face", "7" }, { "ui.text", "1" }, { "ui.bevel_dark", "2" }, { "ui.field", "3" },
        { "ui.field_text", "4" }, { "ui.focus", "6" }, { "wm.face", "9" }, { NULL, NULL },
    };
    wm_theme t;
    char errors[256];
    assert(wm_theme_load(table_get, good, &t, errors, sizeof errors) == 0);
    assert(t.ui_face == 7 && t.ui_text == 1 && t.ui_bevel_dark == 2 && t.ui_field == 3);
    assert(t.ui_field_text == 4 && t.ui_focus == 6);

    pair bad[] = { { "ui.face", "16" }, { "ui.focus", "none" }, { NULL, NULL } };
    assert(wm_theme_load(table_get, bad, &t, errors, sizeof errors) == 2);
    assert(t.ui_face == 15 && t.ui_focus == 0);
    assert(strstr(errors, "ui.face = 16: not a color 0-15; default 15 used\n") != NULL);
    assert(strstr(errors, "ui.focus = none: not a color 0-15; default 0 used\n") != NULL);
}

// The system monitor's keys (task 9.18b).
static void test_theme_monitor_keys(void)
{
    wm_theme t;
    char errors[256];
    pair none[] = { { NULL, NULL } };
    assert(wm_theme_load(table_get, none, &t, errors, sizeof errors) == 0);
    assert(t.show_monitor && t.monitor == 15 && t.monitor_back == WM_THEME_NONE);

    pair good[] = { { "wm.show_monitor", "no" }, { "wm.monitor", "9" }, { "wm.monitor_back", "4" },
                    { NULL, NULL } };
    assert(wm_theme_load(table_get, good, &t, errors, sizeof errors) == 0);
    assert(!t.show_monitor && t.monitor == 9 && t.monitor_back == 4);

    pair bad[] = { { "wm.show_monitor", "maybe" }, { "wm.monitor", "none" }, { NULL, NULL } };
    assert(wm_theme_load(table_get, bad, &t, errors, sizeof errors) == 2);
    assert(t.show_monitor && t.monitor == 15);
    assert(strstr(errors, "wm.show_monitor = maybe: not yes or no; default yes used\n") != NULL);
}

// THEME's table: [ui] keys and the [wm] ones that mean the same.
static void test_theme_colors(void)
{
    wm_theme t;
    wm_theme_defaults(&t);
    uint8_t c[WM_THEME_COLORS_MAX];
    assert(wm_theme_colors(&t, c, WM_THEME_COLORS_MAX) == WM_COLOR_COUNT);
    const uint8_t want[WM_COLOR_COUNT] = { 15, 0, 5, 0, 5, 0, 15, 0, 3, 15, 0 };
    assert(memcmp(c, want, WM_COLOR_COUNT) == 0);

    pair p[] = {
        { "ui.face", "7" }, { "wm.menu_disabled", "8" }, { "wm.edge", "1" }, { "wm.bevel", "none" },
        { "ui.bevel_dark", "2" }, { "wm.highlight", "4" }, { "wm.highlight_text", "6" },
        { NULL, NULL },
    };
    char errors[64];
    assert(wm_theme_load(table_get, p, &t, errors, sizeof errors) == 0);
    assert(wm_theme_colors(&t, c, WM_THEME_COLORS_MAX) == WM_COLOR_COUNT);
    assert(c[WM_COLOR_FACE] == 7 && c[WM_COLOR_TEXT_DISABLED] == 8 && c[WM_COLOR_EDGE] == 1);
    assert(c[WM_COLOR_BEVEL_LIGHT] == 7);   // bevel none: FACE
    assert(c[WM_COLOR_BEVEL_DARK] == 2 && c[WM_COLOR_HIGHLIGHT] == 4);
    assert(c[WM_COLOR_HIGHLIGHT_TEXT] == 6);

    memset(c, 99, sizeof c);
    assert(wm_theme_colors(&t, c, 3) == 3 && c[2] == 8 && c[3] == 99);   // cut to max
}

// ---- Menu sets -----------------------------------------------------------

#define I(d, f, id, mods, key, label) ((wm_menu_item){ d, f, id, mods, key, label })

static uint8_t bytes[WM_OUT_MSGSIZE];
static char why[128];

static int parse(const wm_menu_item *items, size_t n, wm_menu **m)
{
    int len = wm_menu_encode(items, n, bytes, sizeof bytes);
    assert(len >= 0);
    why[0] = '\0';
    return wm_menu_parse(bytes, (size_t)len, (uint16_t)n, m, why, sizeof why);
}

// items must be refused, with why holding text.
static void refused(const wm_menu_item *items, size_t n, const char *text)
{
    wm_menu *m = (wm_menu *)1;
    int r = parse(items, n, &m);
    if (r != -EINVAL || strstr(why, text) == NULL) {
        fprintf(stderr, "expected \"%s\", got %d \"%s\"\n", text, r, why);
        assert(false);
    }
    assert(m == NULL);
}

#define REFUSED(text, ...) do {                                              \
        wm_menu_item items_[] = { __VA_ARGS__ };                             \
        refused(items_, sizeof items_ / sizeof items_[0], text);             \
    } while (0)

#define CTRL WM_MOD_CTRL
#define SHIFT WM_MOD_SHIFT
#define ALT WM_MOD_ALT

// The demo's menus: every feature.
static const wm_menu_item demo[] = {
    I(0, 0, 0, 0, 0, "File"),                                   // 0
    I(1, 0, 1, CTRL, 'n', "New"),                               // 1
    I(1, 0, 2, CTRL, 'O', "Open…"),                             // 2
    I(1, 0, 0, 0, 0, "Open Recent"),                            // 3
    I(2, 0, 10, 0, 0, "a.txt"),                                 // 4
    I(2, WM_MENU_DISABLED, 11, 0, 0, "b.txt"),                  // 5
    I(2, 0, 12, 0, 0, "c.txt"),                                 // 6
    I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""),                       // 7
    I(1, 0, 3, CTRL, 's', "Save"),                              // 8
    I(1, WM_MENU_DISABLED, 4, CTRL | SHIFT, 's', "Save As…"),   // 9
    I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""),                       // 10
    I(1, WM_MENU_CHECKED, 5, 0, 0, "Auto-save"),                // 11
    I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""),                       // 12
    I(1, 0, 6, CTRL, 'q', "Quit"),                              // 13
    I(0, 0, 0, 0, 0, "Edit"),                                   // 14
    I(1, WM_MENU_DISABLED, 20, CTRL, 'z', "Undo"),              // 15
    I(1, 0, 21, 0, WM_KEY_HID(0x4C), "Delete"),                 // 16
    I(1, 0, 22, ALT, WM_KEY_HID(0x3D), "Close"),                // 17
    I(0, 0, 0, 0, 0, "Help"),                                   // 18
    I(1, 0, 30, 0, 0, "About"),                                 // 19
    I(0, 0, 0, 0, 0, "Grey"),                                   // 20
    I(1, WM_MENU_DISABLED, 40, 0, 0, "One"),                    // 21
    I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""),                       // 22
    I(1, WM_MENU_DISABLED, 41, 0, 0, "Two"),                    // 23
};
#define DEMO_N (sizeof demo / sizeof demo[0])

static wm_menu *demo_menu(void)
{
    wm_menu *m;
    assert(parse(demo, DEMO_N, &m) == 0 && m != NULL && m->n == (int)DEMO_N);
    return m;
}

static void test_valid_set(void)
{
    wm_menu *m = demo_menu();
    assert(strcmp(m->items[2].label, "Open…") == 0 && m->items[2].id == 2);
    assert(m->items[0].parent == -1 && m->items[0].has_children);
    assert(m->items[3].parent == 0 && m->items[3].has_children && m->items[4].parent == 3);
    assert(m->items[8].parent == 0 && !m->items[8].has_children);
    assert(m->items[5].disabled && !m->items[4].disabled && m->items[9].disabled);
    assert(m->items[11].flags & WM_MENU_CHECKED);
    assert(wm_menu_selectable(m, 1) && !wm_menu_selectable(m, 7) && !wm_menu_selectable(m, 9));
    wm_menu_free(m);

    assert(parse(NULL, 0, &m) == 0 && m == NULL);   // count 0: no menus
    // Shift+F10 is the program's (the context menu key, task 9.2.9).
    wm_menu_item shift_f10[] = { I(0, 0, 0, 0, 0, "T"),
                                 I(1, 0, 1, SHIFT, WM_KEY_HID(WM_HID_F10), "a") };
    assert(parse(shift_f10, 2, &m) == 0);
    bool disabled;
    assert(wm_menu_shortcut(m, SHIFT, WM_HID_F10, 0, &disabled) == 1);
    assert(wm_menu_shortcut(m, 0, WM_HID_F10, 0, &disabled) == -1);
    wm_menu_free(m);
    assert(wm_menu_parse(bytes, 3, 0, &m, why, sizeof why) == -EINVAL);
}

static void test_refusals(void)
{
    REFUSED("item 0: depth 1, not a title", I(1, 0, 1, 0, 0, "x"));
    REFUSED("item 2: depth 3 over 2", I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, 0, 0, "a"),
            I(3, 0, 2, 0, 0, "b"));
    REFUSED("item 1: depth jumps 0 -> 2", I(0, 0, 0, 0, 0, "T"), I(2, 0, 1, 0, 0, "a"));
    REFUSED("item 0: title \"T\" has no items", I(0, 0, 0, 0, 0, "T"), I(0, 0, 0, 0, 0, "U"),
            I(1, 0, 1, 0, 0, "a"));
    REFUSED("item 1: \"a\" lists only separators", I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, 0, 0, "a"),
            I(2, WM_MENU_SEPARATOR, 0, 0, 0, ""));
    REFUSED("item 0: \"T\" lists only separators", I(0, 0, 0, 0, 0, "T"),
            I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""));
    REFUSED("item 0: an empty title", I(0, 0, 0, 0, 0, ""), I(1, 0, 1, 0, 0, "a"));
    REFUSED("item 0: a separator as a title", I(0, WM_MENU_SEPARATOR, 0, 0, 0, ""),
            I(1, 0, 1, 0, 0, "a"));
    REFUSED("item 2: a separator with a submenu", I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, 0, 0, "a"),
            I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""), I(2, 0, 1, 0, 0, "b"));
    REFUSED("item 0: a shortcut on a title", I(0, 0, 0, CTRL, 't', "T"), I(1, 0, 1, 0, 0, "a"));
    REFUSED("item 1: a shortcut on a submenu's parent", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, CTRL, 'p', "P"), I(2, 0, 2, 0, 0, "a"));
    REFUSED("item 1: a label of 41 bytes, over 40", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, 0, 0, "12345678901234567890123456789012345678901"));
    REFUSED("item 0: a label of 21 bytes, over 20", I(0, 0, 0, 0, 0, "123456789012345678901"),
            I(1, 0, 1, 0, 0, "a"));
    REFUSED("item 2: shortcut Ctrl+S already on item 1", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, CTRL, 's', "a"), I(1, 0, 2, CTRL, 'S', "b"));
    REFUSED("item 2: shortcut F5 already on item 1", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, 0, WM_KEY_HID(0x3E), "a"), I(1, 0, 2, 0, WM_KEY_HID(0x3E), "b"));
    REFUSED("item 1: F10 is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, CTRL, WM_KEY_HID(WM_HID_F10), "a"));
    REFUSED("item 1: F10 is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, 0, WM_KEY_HID(WM_HID_F10), "a"));
    REFUSED("item 1: Ctrl+Alt+W is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, CTRL | ALT, 'w', "a"));
    REFUSED("item 1: Ctrl+Alt+Backspace is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, CTRL | ALT, WM_KEY_HID(WM_HID_BACKSPACE), "a"));
    REFUSED("item 1: Alt+Tab is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, ALT | SHIFT, WM_KEY_HID(WM_HID_TAB), "a"));
    REFUSED("item 1: Alt+1..4 is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, ALT, '2', "a"));
    REFUSED("item 1: Alt+1..4 is the window manager's key", I(0, 0, 0, 0, 0, "T"),
            I(1, 0, 1, ALT | SHIFT, WM_KEY_HID(0x21), "a"));
    {   // Ctrl+2 and Alt+5 are free
        wm_menu_item ok[] = { I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, CTRL, '2', "a"),
                              I(1, 0, 2, ALT, '5', "b") };
        wm_menu *m;
        assert(parse(ok, 3, &m) == 0);
        wm_menu_free(m);
    }
    REFUSED("not a HID code", I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, 0, WM_KEY_HID(0x100), "a"));

    // More than 12 titles; more than 255 items.
    wm_menu_item many[300];
    for (int i = 0; i < 26; i += 2) {
        many[i] = I(0, 0, 0, 0, 0, "T");
        many[i + 1] = I(1, 0, 1, 0, 0, "a");
    }
    refused(many, 26, "item 24: more than 12 titles");
    many[0] = I(0, 0, 0, 0, 0, "T");
    for (int i = 1; i < 300; i++)
        many[i] = I(1, 0, (uint16_t)i, 0, 0, "a");
    wm_menu *m;
    assert(parse(many, 255, &m) == 0);
    wm_menu_free(m);
    refused(many, 256, "256 items, more than 255");

    // The bytes don't hold count whole items, or hold more.
    wm_menu_item two[] = { I(0, 0, 0, 0, 0, "T"), I(1, 0, 1, 0, 0, "a") };
    int len = wm_menu_encode(two, 2, bytes, sizeof bytes);
    assert(wm_menu_parse(bytes, (size_t)len - 1, 2, &m, why, sizeof why) == -EINVAL);
    assert(strstr(why, "item 1: the bytes end in it") != NULL);
    assert(wm_menu_parse(bytes, (size_t)len, 3, &m, why, sizeof why) == -EINVAL);
    assert(wm_menu_parse(bytes, (size_t)len, 1, &m, why, sizeof why) == -EINVAL);
    assert(strstr(why, "bytes after the last item") != NULL);
}

// ---- Layout --------------------------------------------------------------

static const wm_menu_metrics mx = { .font_w = 7, .font_h = 14, .bar_h = 18, .row_h = 16,
                                    .shadow = 2, .screen_w = 640, .screen_h = 480 };

static void test_layout(void)
{
    wm_menu *m = demo_menu();
    wm_menu_titles t;
    wm_menu_bar_layout(m, &mx, &t);
    assert(t.n == 4 && t.item[0] == 0 && t.item[1] == 14 && t.item[2] == 18 && t.item[3] == 20);
    assert(t.x[0] == WM_BAR_LEFT && t.w[0] == (4 + 2) * 7 && t.x[1] == WM_BAR_LEFT + 42);

    // File: label "Open Recent" (11) and shortcut "Ctrl+Shift+S" (12).
    static wm_menu_list drop, sub;
    wm_menu_drop_layout(m, &t, 0, &mx, &drop);
    assert(drop.r.x == WM_BAR_LEFT && drop.r.y == 18);
    assert(drop.n == 10 && drop.item[0] == 1 && drop.item[2] == 3 && drop.item[3] == 7);
    assert(drop.y[0] == 2 && drop.h[0] == 16 && drop.h[3] == 6 && drop.y[4] == 2 + 3 * 16 + 6);
    assert(drop.label_x == 12 && drop.shortcut_x == 12 + 11 * 7 + 14);
    assert(drop.w == drop.shortcut_x + 12 * 7 + 2 + 7 + 5 && drop.r.w == drop.w + 2);
    assert(drop.r.h == 2 + 7 * 16 + 3 * 6 + 2 + 2);

    // The submenu at Open Recent's row, right of the drop-down.
    wm_menu_sub_layout(m, &drop, 3, &mx, &sub);
    assert(sub.r.x == drop.r.x + drop.w - 1 && sub.r.y == 18 + 2 * 16 && sub.n == 3);

    // Near the right edge: the drop-down shifts left, the submenu opens left.
    wm_menu_item edge[] = {
        I(0, 0, 0, 0, 0, "Aaaaaaaaaa"), I(1, 0, 1, 0, 0, "a"),
        I(0, 0, 0, 0, 0, "Bbbbbbbbbb"), I(1, 0, 2, 0, 0, "b"),
        I(0, 0, 0, 0, 0, "Sub"), I(1, 0, 0, 0, 0, "Recent"), I(2, 0, 3, 0, 0, "x.txt"),
    };
    wm_menu *e;
    assert(parse(edge, 7, &e) == 0);
    wm_menu_metrics narrow = mx;
    narrow.screen_w = 250;
    wm_menu_titles t2;
    wm_menu_bar_layout(e, &narrow, &t2);
    assert(t2.n == 3 && t2.x[2] == WM_BAR_LEFT + 84 + 84 && t2.w[2] == 35);
    wm_menu_drop_layout(e, &t2, 4, &narrow, &drop);
    assert(drop.w == 68 && drop.r.x == 250 - 70);
    wm_menu_sub_layout(e, &drop, 5, &narrow, &sub);
    assert(sub.r.w == 63 && sub.r.x == drop.r.x - 63 + 1 + 2);
    narrow.screen_w = 400;   // room on the right
    wm_menu_bar_layout(e, &narrow, &t2);
    wm_menu_drop_layout(e, &t2, 4, &narrow, &drop);
    wm_menu_sub_layout(e, &drop, 5, &narrow, &sub);
    assert(drop.r.x == 192 && sub.r.x == 192 + 68 - 1);
    wm_menu_free(e);

    // Titles that don't fit are left out.
    narrow.screen_w = WM_BAR_LEFT + 42 + 41;
    wm_menu_bar_layout(m, &narrow, &t2);
    assert(t2.n == 1);

    // A drop-down taller than the screen is cut.
    wm_menu_metrics low = mx;
    low.screen_h = 18 + 60;
    wm_menu_drop_layout(m, &t, 0, &low, &drop);
    assert(drop.r.h == 60 && drop.n == 4);   // rows end by 60 - 2 - 2: 3 items, a separator
    wm_menu_free(m);
}

// ---- Shortcuts -----------------------------------------------------------

// The bar's own titles around a program's (task 9.1.2): the menus joined,
// the Start title at the left, Wi-Fi and the clock flush right, and the
// keys running across all of them.
static void test_joined_bar(void)
{
    wm_menu_item start_items[] = { I(0, 0, 0, 0, 0, "Ace of Clubs"), I(1, 0, 1, 0, 0, "About"),
                                   I(1, 0, 0, 0, 0, "Demos"), I(2, 0, 16, 0, 0, "WM demo") };
    wm_menu_item wifi_items[] = { I(0, 0, 0, 0, 0, "Wi-Fi"),
                                  I(1, WM_MENU_DISABLED, 0, 0, 0, "home") };
    wm_menu_item clock_items[] = { I(0, 0, 0, 0, 0, "Clock"),
                                   I(1, WM_MENU_DISABLED, 0, 0, 0, "Monday") };
    wm_menu *start, *wifi, *clock;
    assert(parse(start_items, 4, &start) == 0 && parse(wifi_items, 2, &wifi) == 0);
    assert(parse(clock_items, 2, &clock) == 0);
    wm_menu *program = demo_menu();
    const wm_menu *parts[4] = { start, program, wifi, clock };
    int first[5];
    wm_menu *m = wm_menu_join(parts, 4, first);
    assert(m != NULL && first[0] == 0 && first[1] == 4 && first[2] == 4 + program->n);
    assert(first[3] == first[2] + 2 && first[4] == m->n && m->n == 8 + program->n);
    assert(strcmp(m->items[3].label, "WM demo") == 0 && m->items[3].parent == 2);
    assert(m->items[first[1] + 1].parent == first[1]);   // the program's, shifted
    assert(strcmp(m->items[first[3] + 1].label, "Monday") == 0 && m->items[first[3] + 1].disabled);

    wm_menu_metrics bar = mx;
    bar.left_w = WM_BAR_LEFT;
    bar.right_n = 2;
    bar.right_w[0] = 25;
    bar.right_w[1] = 47;
    wm_menu_titles t;
    wm_menu_bar_layout(m, &bar, &t);
    assert(t.n == 7 && t.item[0] == 0 && t.x[0] == 0 && t.w[0] == WM_BAR_LEFT);
    assert(t.item[1] == first[1] && t.x[1] == WM_BAR_LEFT);
    assert(t.item[5] == first[2] && t.x[5] == 640 - 72 && t.w[5] == 25);
    assert(t.item[6] == first[3] && t.x[6] == 640 - 47 && t.w[6] == 47);

    // Program titles that don't fit before the right ones are left out.
    wm_menu_metrics narrow = bar;
    narrow.screen_w = WM_BAR_LEFT + 42 + 72 + 10;
    wm_menu_bar_layout(m, &narrow, &t);
    assert(t.n == 4 && t.item[1] == first[1] && t.item[2] == first[2] && t.item[3] == first[3]);

    // The desktop cells' room (task 9.14b): program titles stop before it.
    wm_menu_metrics cells = narrow;
    cells.desks_w = 40;
    wm_menu_bar_layout(m, &cells, &t);
    assert(t.n == 3 && t.item[1] == first[2] && t.item[2] == first[3]);   // the program's title no longer fits
    cells = bar;
    cells.desks_w = 40;
    wm_menu_bar_layout(m, &cells, &t);
    assert(t.n == 7 && t.x[5] == 640 - 72);   // the right titles stay put

    // A maximized window's buttons (task 9.20): the right titles end at
    // screen_w - buttons_w, the desktop cells' room moves with them, and no
    // program title overlaps the buttons. 0 is today's layout.
    wm_menu_titles t0;
    wm_menu_bar_layout(m, &bar, &t0);
    wm_menu_metrics btn = bar;
    btn.buttons_w = 3 * 18;
    wm_menu_bar_layout(m, &btn, &t);
    assert(t.n == t0.n && t.item[6] == first[3] && t.x[6] + t.w[6] == 640 - 54);
    assert(t.x[5] == t0.x[5] - 54 && t.x[1] == t0.x[1]);
    btn.screen_w = WM_BAR_LEFT + 42 + 72 + 10 + 54;   // `narrow` plus the buttons
    wm_menu_bar_layout(m, &btn, &t);
    assert(t.n == 4 && t.x[3] + t.w[3] == btn.screen_w - 54);
    for (int i = 0; i + 1 < t.n; i++)
        assert(t.x[i] + t.w[i] <= t.x[i + 1]);
    btn = bar;
    btn.buttons_w = 54;
    btn.screen_w = 150;   // too narrow for the program's titles and the buttons
    wm_menu_bar_layout(m, &btn, &t);
    for (int i = 0; i < t.n; i++)
        assert(t.x[i] + t.w[i] <= 150 - 54 || t.item[i] >= first[2]);   // only right titles reach the buttons' side

    // Keys: F10 on the program's first title; Right runs to Wi-Fi, the clock,
    // then wraps to the Start title.
    wm_menu_state s = WM_MENU_CLOSED;
    wm_menu_open_title_keys(&s, m, first[1]);
    assert(s.title == first[1] && s.item == first[1] + 1);
    wm_menu_bar_layout(m, &bar, &t);
    s.title = t.item[4];   // the program's last title
    s.item = -1;
    wm_menu_key(&s, m, &bar, WM_HID_RIGHT);
    assert(s.title == first[2] && s.item == -1);   // only disabled lines: nothing lit
    wm_menu_key(&s, m, &bar, WM_HID_RIGHT);
    assert(s.title == first[3]);
    wm_menu_key(&s, m, &bar, WM_HID_RIGHT);
    assert(s.title == 0 && s.item == 1);
    wm_menu_key(&s, m, &bar, WM_HID_LEFT);
    assert(s.title == first[3]);

    // Clicking the clock opens it; its drop-down stays on the screen.
    s = WM_MENU_CLOSED;
    wm_menu_pointer(&s, m, &bar, WM_MENU_PRESS, 640 - 10, 5);
    assert(s.title == first[3]);
    wm_menu_list drop;
    wm_menu_bar_layout(m, &bar, &t);
    wm_menu_drop_layout(m, &t, first[3], &bar, &drop);
    assert(drop.r.x + drop.r.w <= 640);

    wm_menu_free(m);
    wm_menu_free(program);
    wm_menu_free(start);
    wm_menu_free(wifi);
    wm_menu_free(clock);
}

static void test_shortcuts(void)
{
    wm_menu *m = demo_menu();
    bool disabled = true;
    assert(wm_menu_shortcut(m, CTRL, 0x16, 's', &disabled) == 8 && !disabled);
    assert(wm_menu_shortcut(m, CTRL, 0x16, 'S', &disabled) == 8);   // Caps Lock
    assert(wm_menu_shortcut(m, CTRL, 0x12, 'o', &disabled) == 2);   // declared 'O'
    assert(wm_menu_shortcut(m, CTRL | SHIFT, 0x16, 'S', &disabled) == 9 && disabled);
    assert(wm_menu_shortcut(m, 0, 0x16, 's', &disabled) == -1);
    assert(wm_menu_shortcut(m, CTRL | ALT, 0x16, 's', &disabled) == -1);
    assert(wm_menu_shortcut(m, CTRL, 0x1D, 'z', &disabled) == 15 && disabled);
    assert(wm_menu_shortcut(m, 0, 0x4C, 0x7F, &disabled) == 16 && !disabled);   // HID Delete
    assert(wm_menu_shortcut(m, ALT, 0x3D, 0, &disabled) == 17);
    assert(wm_menu_shortcut(m, 0, 0x3D, 0, &disabled) == -1);
    assert(wm_menu_shortcut(m, CTRL, 0x3D, 0, &disabled) == -1);
    assert(wm_menu_shortcut(NULL, CTRL, 0x16, 's', &disabled) == -1);
    wm_menu_free(m);

    char text[32];
    wm_menu_shortcut_text(CTRL, 'q', text, sizeof text);
    assert(strcmp(text, "Ctrl+Q") == 0);
    wm_menu_shortcut_text(CTRL | SHIFT, 's', text, sizeof text);
    assert(strcmp(text, "Ctrl+Shift+S") == 0);
    wm_menu_shortcut_text(ALT, WM_KEY_HID(0x3D), text, sizeof text);
    assert(strcmp(text, "Alt+F4") == 0);
    wm_menu_shortcut_text(0, WM_KEY_HID(0x4C), text, sizeof text);
    assert(strcmp(text, "Del") == 0);
    wm_menu_shortcut_text(0, WM_KEY_HID(0x3E), text, sizeof text);
    assert(strcmp(text, "F5") == 0);
    wm_menu_shortcut_text(WM_MOD_SUPER | ALT, 0xE9, text, sizeof text);
    assert(strcmp(text, "Alt+Super+É") == 0);
}

// ---- Navigation ----------------------------------------------------------

typedef struct {
    wm_menu *m;
    wm_menu_state s;
    wm_menu_titles t;
    wm_menu_list drop, sub;
} nav;

static void nav_layout(nav *n)
{
    wm_menu_bar_layout(n->m, &mx, &n->t);
    if (n->s.popup)
        wm_menu_popup_layout(n->m, n->s.x, n->s.y, &mx, &n->drop);
    else if (n->s.title >= 0)
        wm_menu_drop_layout(n->m, &n->t, n->s.title, &mx, &n->drop);
    if (n->s.sub >= 0)
        wm_menu_sub_layout(n->m, &n->drop, n->s.sub, &mx, &n->sub);
}

// The centre of title i, and of a list's row for item.
static void title_at(nav *n, int i, int *x, int *y)
{
    *x = n->t.x[i] + n->t.w[i] / 2;
    *y = 5;
}

static void row_at(const wm_menu_list *l, int item, int *x, int *y)
{
    for (int i = 0; i < l->n; i++) {
        if (l->item[i] == item) {
            *x = l->r.x + 20;
            *y = l->r.y + l->y[i] + l->h[i] / 2;
            return;
        }
    }
    assert(false);
}

static wm_menu_out ptr(nav *n, wm_menu_pointer_kind k, int x, int y)
{
    wm_menu_out o = wm_menu_pointer(&n->s, n->m, &mx, k, x, y);
    nav_layout(n);
    return o;
}

static wm_menu_out key(nav *n, uint8_t hid)
{
    wm_menu_out o = wm_menu_key(&n->s, n->m, &mx, hid);
    nav_layout(n);
    return o;
}

static void test_mouse(void)
{
    static nav n;
    n.m = demo_menu();
    n.s = WM_MENU_CLOSED;
    nav_layout(&n);
    int x, y;

    // Press on File opens it; drag to Save; release picks it.
    title_at(&n, 0, &x, &y);
    wm_menu_out o = ptr(&n, WM_MENU_PRESS, x, y);
    assert(o.pick == -1 && !o.closed && n.s.title == 0 && n.s.item == -1 && n.s.held);
    row_at(&n.drop, 8, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.item == 8);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 8 && o.closed && n.s.title == -1);

    // Click, then click: the release on the title keeps it open.
    title_at(&n, 0, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == -1 && !o.closed && n.s.title == 0 && !n.s.held);
    // A release over a disabled item, a separator or nothing keeps it open.
    row_at(&n.drop, 9, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == -1 && n.s.title == 0 && n.s.item == -1);
    row_at(&n.drop, 7, &x, &y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == -1 && n.s.title == 0);
    row_at(&n.drop, 13, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 13);

    // Motion over another title switches menus.
    title_at(&n, 0, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    ptr(&n, WM_MENU_RELEASE, x, y);
    title_at(&n, 1, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.title == 14 && n.s.item == -1);
    title_at(&n, 0, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.title == 0);

    // Resting over a parent opens its submenu; back in the drop-down closes it.
    row_at(&n.drop, 3, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.item == 3 && n.s.sub == 3 && n.s.sub_item == -1);
    row_at(&n.sub, 4, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.sub_item == 4 && n.s.item == 3);
    row_at(&n.sub, 5, &x, &y);   // disabled
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.sub_item == -1);
    row_at(&n.drop, 3, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.sub == 3 && n.s.sub_item == -1);
    row_at(&n.drop, 2, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.item == 2 && n.s.sub == -1);
    // Pick in a submenu.
    row_at(&n.drop, 3, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    row_at(&n.sub, 6, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 6 && o.closed);
    // A release over a parent doesn't pick it.
    title_at(&n, 0, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    row_at(&n.drop, 3, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == -1 && n.s.sub == 3);

    // A press outside closes, and is swallowed; on the open title, closes.
    o = ptr(&n, WM_MENU_PRESS, 600, 400);
    assert(o.closed && o.swallow && n.s.title == -1);
    o = ptr(&n, WM_MENU_PRESS, 600, 400);   // closed: not the menus'
    assert(!o.closed && !o.swallow);
    title_at(&n, 0, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    ptr(&n, WM_MENU_RELEASE, x, y);
    o = ptr(&n, WM_MENU_PRESS, x, y);
    assert(o.closed && !o.swallow && n.s.title == -1);
    wm_menu_free(n.m);
}

static void test_keys(void)
{
    static nav n;
    n.m = demo_menu();
    n.s = WM_MENU_CLOSED;
    nav_layout(&n);
    wm_menu_open_title_keys(&n.s, n.m, 0);
    assert(n.s.title == 0 && n.s.item == 1);
    key(&n, WM_HID_DOWN);
    assert(n.s.item == 2);
    key(&n, WM_HID_UP);
    key(&n, WM_HID_UP);   // wraps to the last
    assert(n.s.item == 13);
    key(&n, WM_HID_UP);   // skips the separator
    assert(n.s.item == 11);
    key(&n, WM_HID_UP);   // skips the separator and disabled Save As
    assert(n.s.item == 8);
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_DOWN);   // wraps to the first
    assert(n.s.item == 1);

    // Right/Left change titles, wrapping.
    key(&n, WM_HID_RIGHT);
    assert(n.s.title == 14 && n.s.item == 16);   // Undo is disabled
    key(&n, WM_HID_LEFT);
    key(&n, WM_HID_LEFT);
    assert(n.s.title == 20 && n.s.item == -1);   // only disabled items
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_UP);
    assert(n.s.item == -1);                      // stays put
    key(&n, WM_HID_RIGHT);
    assert(n.s.title == 0);

    // Right on a parent opens it; Left closes it; Enter on a parent opens it.
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_DOWN);
    assert(n.s.item == 3);
    key(&n, WM_HID_RIGHT);
    assert(n.s.sub == 3 && n.s.sub_item == 4);
    key(&n, WM_HID_DOWN);   // skips disabled b.txt
    assert(n.s.sub_item == 6);
    key(&n, WM_HID_LEFT);
    assert(n.s.sub == -1 && n.s.item == 3 && n.s.title == 0);
    key(&n, WM_HID_ENTER);
    assert(n.s.sub == 3 && n.s.sub_item == 4);
    wm_menu_out o = key(&n, WM_HID_ENTER);
    assert(o.pick == 4 && o.closed && n.s.title == -1);

    // Enter on an item picks it; Esc and F10 close.
    wm_menu_open_title_keys(&n.s, n.m, 0);
    o = key(&n, WM_HID_KP_ENTER);
    assert(o.pick == 1);
    wm_menu_open_title_keys(&n.s, n.m, 0);
    o = key(&n, WM_HID_ESC);
    assert(o.closed && o.pick == -1 && n.s.title == -1);
    wm_menu_open_title_keys(&n.s, n.m, 0);
    o = key(&n, WM_HID_F10);
    assert(o.closed && n.s.title == -1);
    o = key(&n, WM_HID_DOWN);   // closed: nothing
    assert(!o.closed && n.s.title == -1);
    wm_menu_free(n.m);
}

// ---- Popup menus (task 9.2.9) ---------------------------------------------

static int popup_parse(const wm_menu_item *items, size_t n, wm_menu **m)
{
    int len = wm_menu_encode(items, n, bytes, sizeof bytes);
    assert(len >= 0);
    why[0] = '\0';
    return wm_menu_popup_parse(bytes, (size_t)len, (uint16_t)n, m, why, sizeof why);
}

#define POPUP_REFUSED(text, ...) do {                                        \
        wm_menu_item items_[] = { __VA_ARGS__ };                             \
        wm_menu *m_ = (wm_menu *)1;                                          \
        int r_ = popup_parse(items_, sizeof items_ / sizeof items_[0], &m_); \
        if (r_ != -EINVAL || strstr(why, text) == NULL) {                    \
            fprintf(stderr, "expected \"%s\", got %d \"%s\"\n", text, r_, why); \
            assert(false);                                                   \
        }                                                                    \
        assert(m_ == NULL);                                                  \
    } while (0)

static const wm_menu_item popup_items[] = {
    I(0, 0, 1, CTRL, 'x', "Cut"),                               // 1
    I(0, 0, 2, 0, 0, "Copy"),                                   // 2
    I(0, WM_MENU_SEPARATOR, 0, 0, 0, ""),                       // 3
    I(0, WM_MENU_DISABLED, 3, 0, 0, "Paste"),                   // 4
    I(0, WM_MENU_CHECKED, 4, 0, 0, "Wrap"),                     // 5
    I(0, 0, 0, 0, 0, "More"),                                   // 6
    I(1, 0, 5, 0, 0, "One"),                                    // 7
    I(1, 0, 6, 0, 0, "Two"),                                    // 8
};
#define POPUP_N (sizeof popup_items / sizeof popup_items[0])

static wm_menu *popup_menu(void)
{
    wm_menu *m;
    assert(popup_parse(popup_items, POPUP_N, &m) == 0 && m != NULL && m->n == (int)POPUP_N + 1);
    return m;
}

static void test_popup_set(void)
{
    wm_menu *m = popup_menu();
    assert(m->items[0].depth == 0 && m->items[0].has_children && m->items[0].parent == -1);
    assert(m->items[1].depth == 1 && m->items[1].parent == 0 && m->items[1].id == 1);
    assert(strcmp(m->items[1].label, "Cut") == 0 && m->items[1].key == 'x');
    assert(m->items[6].has_children && m->items[7].depth == 2 && m->items[7].parent == 6);
    assert(m->items[4].disabled && !wm_menu_selectable(m, 3));
    wm_menu_free(m);

    m = (wm_menu *)1;
    assert(wm_menu_popup_parse(bytes, 0, 0, &m, why, sizeof why) == -EINVAL && m == NULL);
    assert(strstr(why, "no items") != NULL);
    POPUP_REFUSED("no item can be picked", I(0, WM_MENU_SEPARATOR, 0, 0, 0, ""),
                  I(0, WM_MENU_SEPARATOR, 0, 0, 0, ""));
    POPUP_REFUSED("no item can be picked", I(0, WM_MENU_DISABLED, 1, 0, 0, "a"));
    POPUP_REFUSED("item 1: depth 2 over 1", I(0, 0, 1, 0, 0, "a"), I(2, 0, 2, 0, 0, "b"));
    POPUP_REFUSED("item 0: depth jumps -1 -> 1", I(1, 0, 1, 0, 0, "a"));
    POPUP_REFUSED("item 1: a label of 41 bytes, over 40", I(0, 0, 1, 0, 0, "a"),
                  I(0, 0, 2, 0, 0, "12345678901234567890123456789012345678901"));
    POPUP_REFUSED("item 0: \"a\" lists only separators", I(0, 0, 1, 0, 0, "a"),
                  I(1, WM_MENU_SEPARATOR, 0, 0, 0, ""), I(0, 0, 2, 0, 0, "b"));
    POPUP_REFUSED("item 1: shortcut Ctrl+S already on item 0", I(0, 0, 1, CTRL, 's', "a"),
                  I(0, 0, 2, CTRL, 's', "b"));
    POPUP_REFUSED("item 0: F10 is the window manager's key",
                  I(0, 0, 1, 0, WM_KEY_HID(WM_HID_F10), "a"));
    // 254 items at most (the menu's own title is the 255th).
    static wm_menu_item many[255];
    for (int i = 0; i < 255; i++)
        many[i] = I(0, 0, (uint16_t)i, 0, 0, "a");
    assert(popup_parse(many, 254, &m) == 0 && m->n == 255);
    wm_menu_free(m);
    assert(popup_parse(many, 255, &m) == -EINVAL && strstr(why, "255 items, more than 254"));
}

static void test_popup_layout(void)
{
    wm_menu *m = popup_menu();
    wm_menu_list l;
    wm_menu_popup_layout(m, 100, 200, &mx, &l);
    assert(l.parent == 0 && l.n == (int)POPUP_N - 2);   // the submenu's two are not in it
    assert(l.r.x == 100 && l.r.y == 200 && l.w > 0 && l.r.w == l.w + mx.shadow);
    // Past the right edge: to the left of the point; past the bottom: above it.
    wm_menu_popup_layout(m, 630, 470, &mx, &l);
    assert(l.r.x == 630 - l.w && l.r.y == 470 - (l.r.h - mx.shadow));
    // Never over the bar.
    wm_menu_popup_layout(m, 0, 5, &mx, &l);
    assert(l.r.x == 0 && l.r.y == mx.bar_h);
    // Too tall: under the bar, cut at the bottom.
    static wm_menu_item many[60];
    for (int i = 0; i < 60; i++)
        many[i] = I(0, 0, (uint16_t)i, 0, 0, "item");
    wm_menu *tall;
    assert(popup_parse(many, 60, &tall) == 0);
    wm_menu_popup_layout(tall, 10, 300, &mx, &l);
    assert(l.r.y == mx.bar_h && l.r.y + l.r.h == mx.screen_h && l.n < 60 && l.n > 20);
    wm_menu_free(tall);
    wm_menu_free(m);
}

static void test_popup_nav(void)
{
    static nav n;
    n.m = popup_menu();
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    assert(n.s.popup && n.s.title == 0 && n.s.item == -1 && n.drop.r.x == 200);
    int x, y;

    // The release of the press that opened it, near the point: nothing.
    wm_menu_out o = ptr(&n, WM_MENU_RELEASE, 202, 153);
    assert(o.pick == -1 && !o.closed && n.s.title == 0);
    // Once moved away, a release over an item picks it.
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    ptr(&n, WM_MENU_MOTION, 203, 152);   // still near
    assert(n.s.fresh);
    row_at(&n.drop, 2, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.item == 2 && !n.s.fresh);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 2 && o.closed && n.s.title == -1 && !n.s.popup);
    // Even back over the point after a move: the release picks.
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    row_at(&n.drop, 1, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    ptr(&n, WM_MENU_MOTION, 200, 150 + 6);
    o = ptr(&n, WM_MENU_RELEASE, 200, 150 + 6);
    assert(o.pick == 1);
    // Click on an item picks; a press outside closes, swallowed; the bar's
    // strip is outside too.
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    row_at(&n.drop, 5, &x, &y);
    ptr(&n, WM_MENU_PRESS, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 5);
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    o = ptr(&n, WM_MENU_PRESS, 600, 400);
    assert(o.closed && o.swallow && o.pick == -1);
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    o = ptr(&n, WM_MENU_PRESS, 10, 5);
    assert(o.closed && o.swallow);
    // Resting on the parent opens its submenu; a release there picks.
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    row_at(&n.drop, 6, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    assert(n.s.sub == 6);
    row_at(&n.sub, 8, &x, &y);
    ptr(&n, WM_MENU_MOTION, x, y);
    o = ptr(&n, WM_MENU_RELEASE, x, y);
    assert(o.pick == 8);

    // Keys: Down from nothing gives the first; disabled and separators skipped.
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    key(&n, WM_HID_DOWN);
    assert(n.s.item == 1);
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_DOWN);   // skips the separator and disabled Paste
    assert(n.s.item == 5);
    key(&n, WM_HID_LEFT);   // the top level: nothing
    key(&n, WM_HID_RIGHT);  // not a parent: nothing
    assert(n.s.title == 0 && n.s.item == 5 && n.s.sub == -1);
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_RIGHT);  // into the submenu
    assert(n.s.sub == 6 && n.s.sub_item == 7);
    key(&n, WM_HID_LEFT);   // out of it
    assert(n.s.sub == -1 && n.s.item == 6);
    key(&n, WM_HID_RIGHT);
    o = key(&n, WM_HID_ESC);   // in a submenu: back one level
    assert(!o.closed && n.s.title == 0 && n.s.sub == -1 && n.s.item == 6);
    o = key(&n, WM_HID_ESC);   // at the top: closed
    assert(o.closed && o.pick == -1 && n.s.title == -1);
    wm_menu_open_popup(&n.s, 200, 150);
    nav_layout(&n);
    key(&n, WM_HID_DOWN);
    key(&n, WM_HID_DOWN);
    o = key(&n, WM_HID_ENTER);
    assert(o.pick == 2 && o.closed);
    wm_menu_free(n.m);
}

int main(void)
{
    test_theme_defaults();
    test_theme_values();
    test_theme_bar_colors();
    test_theme_bad_values();
    test_theme_ui_keys();
    test_theme_monitor_keys();
    test_theme_colors();
    test_valid_set();
    test_refusals();
    test_layout();
    test_joined_bar();
    test_shortcuts();
    test_mouse();
    test_keys();
    test_popup_set();
    test_popup_layout();
    test_popup_nav();
    printf("test_wm_menu: all passed\n");
    return 0;
}
