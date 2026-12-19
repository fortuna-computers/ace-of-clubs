// The window manager's theme (tasks 9.1.1, 9.2.1): colors, the desktop
// pattern, the font and the shadows, from the [wm] settings, and the widget
// colors from the [ui] ones (/sys/etc/system.conf holds the defaults: the
// card demo's look). The WM is the theme's only reader: clients get the
// colors by role (wm_theme_colors, THEME in wm_proto.h). Plain C,
// host-tested (test/test_wm_menu.c): the WM passes a getter over
// ace_config_get, the tests a table.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WM_THEME_NONE 255          // a bevel or shadow color: none

typedef enum {
    WM_PATTERN_NONE,
    WM_PATTERN_DOTS,               // one pixel every 4, every other row offset by 2
    WM_PATTERN_CHECKER,
} wm_pattern;

typedef struct {
    uint8_t desktop;
    wm_pattern desktop_pattern;
    uint8_t desktop_pattern_color;
    uint8_t font;                  // built-in font slot 0-4
    uint8_t bar, bar_text;
    uint8_t menu, menu_text, menu_disabled;
    uint8_t highlight, highlight_text;
    uint8_t edge;
    uint8_t bevel;                 // or WM_THEME_NONE
    uint8_t shadow;                // or WM_THEME_NONE
    uint8_t title, title_text;
    uint8_t title_focused, title_focused_text;
    // The system monitor panel on the desktop (task 9.18b).
    bool show_monitor;
    uint8_t monitor;               // graphs, bar and text
    uint8_t monitor_back;          // the panel's fill, or WM_THEME_NONE: the plain desktop color
    // [ui]: widgets' colors that no [wm] key gives (wm_theme_colors).
    uint8_t ui_face, ui_text, ui_bevel_dark, ui_field, ui_field_text, ui_focus;
} wm_theme;

// A key's value (section "wm" or "ui") into buf: true when it is set (and
// not empty).
typedef bool (*wm_theme_get_fn)(void *ctx, const char *section, const char *key, char *buf,
                                size_t size);

// Read the theme: each key that isn't set gets its default; a bad value
// gets the default too, and a line in errors ("wm.desktop = 99: not a
// color 0-15; default 2 used", lines ending in '\n', cut to size). Returns
// how many values were bad.
int wm_theme_load(wm_theme_get_fn get, void *ctx, wm_theme *t, char *errors, size_t size);

// The defaults alone.
void wm_theme_defaults(wm_theme *t);

// The color table clients get (THEME), indexed by wm_color_role
// (wm_proto.h): up to max colors; returns how many (WM_COLOR_COUNT at most).
// A bevel of none gives FACE as the light side.
int wm_theme_colors(const wm_theme *t, uint8_t *colors, int max);

// A built-in font's cell size (slots 0-4).
int wm_font_w(uint8_t font);
int wm_font_h(uint8_t font);

// Sizes that follow the font: the bar and a title bar, a menu row.
int wm_theme_bar_h(const wm_theme *t);
int wm_theme_row_h(const wm_theme *t);

// The menu bar's colours: the bar's background, its texts and icons, and what
// is lit (an open title, the current desktop cell, a pressed button).
typedef struct {
    uint8_t fill, text;
    uint8_t lit, lit_text;
} wm_bar_colors;

// maximized (the focused window is maximized and the bar is its title bar)
// gives title_focused/title_focused_text, lit as menu/menu_text; otherwise
// bar/bar_text, lit as highlight/highlight_text (task 9.27).
wm_bar_colors wm_theme_bar_colors(const wm_theme *t, bool maximized);

// The shadow's width (0 when it's off).
int wm_theme_shadow_w(const wm_theme *t);
