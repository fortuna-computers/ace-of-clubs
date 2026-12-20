// The theme's keys, defaults and checks (wm_theme.h).
#include "wm_theme.h"

#include "wm_art_data.h"
#include "wm_proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    COLOR,            // 0-15
    COLOR_OR_NONE,    // 0-15 or none
    PATTERN,          // none, dots, checker
    FONT,             // 0-4
    YES_NO,           // yes or no
} kind;

// Every key: its kind, where it goes, and its default (the card demo look,
// as /sys/etc/system.conf has it).
static const struct {
    const char *section;
    const char *key;
    kind kind;
    size_t at;
    const char *dflt;
} keys[] = {
    { "wm", "desktop", COLOR, offsetof(wm_theme, desktop), "2" },
    { "wm", "desktop_pattern", PATTERN, offsetof(wm_theme, desktop_pattern), "dots" },
    { "wm", "desktop_pattern_color", COLOR, offsetof(wm_theme, desktop_pattern_color), "4" },
    { "wm", "font", FONT, offsetof(wm_theme, font), "0" },
    { "wm", "bar", COLOR, offsetof(wm_theme, bar), "15" },
    { "wm", "bar_text", COLOR, offsetof(wm_theme, bar_text), "0" },
    { "wm", "menu", COLOR, offsetof(wm_theme, menu), "15" },
    { "wm", "menu_text", COLOR, offsetof(wm_theme, menu_text), "0" },
    { "wm", "menu_disabled", COLOR, offsetof(wm_theme, menu_disabled), "5" },
    { "wm", "highlight", COLOR, offsetof(wm_theme, highlight), "3" },
    { "wm", "highlight_text", COLOR, offsetof(wm_theme, highlight_text), "15" },
    { "wm", "edge", COLOR, offsetof(wm_theme, edge), "0" },
    { "wm", "bevel", COLOR_OR_NONE, offsetof(wm_theme, bevel), "5" },
    { "wm", "shadow", COLOR_OR_NONE, offsetof(wm_theme, shadow), "0" },
    { "wm", "title", COLOR, offsetof(wm_theme, title), "15" },
    { "wm", "title_text", COLOR, offsetof(wm_theme, title_text), "0" },
    { "wm", "title_focused", COLOR, offsetof(wm_theme, title_focused), "3" },
    { "wm", "title_focused_text", COLOR, offsetof(wm_theme, title_focused_text), "15" },
    { "wm", "show_monitor", YES_NO, offsetof(wm_theme, show_monitor), "yes" },
    { "wm", "monitor", COLOR, offsetof(wm_theme, monitor), "15" },
    { "wm", "monitor_back", COLOR_OR_NONE, offsetof(wm_theme, monitor_back), "none" },
    { "ui", "face", COLOR, offsetof(wm_theme, ui_face), "15" },
    { "ui", "text", COLOR, offsetof(wm_theme, ui_text), "0" },
    { "ui", "bevel_dark", COLOR, offsetof(wm_theme, ui_bevel_dark), "0" },
    { "ui", "field", COLOR, offsetof(wm_theme, ui_field), "15" },
    { "ui", "field_text", COLOR, offsetof(wm_theme, ui_field_text), "0" },
    { "ui", "focus", COLOR, offsetof(wm_theme, ui_focus), "0" },
};

#define KEYS (sizeof keys / sizeof keys[0])

static const char *const patterns[] = { "none", "dots", "checker" };

// What a kind allows, for the messages.
static const char *const allowed[] = {
    [COLOR] = "not a color 0-15",
    [COLOR_OR_NONE] = "not a color 0-15 or none",
    [PATTERN] = "not none, dots or checker",
    [FONT] = "not a font 0-4",
    [YES_NO] = "not yes or no",
};

static const uint8_t font_sizes[][2] = { { 7, 14 }, { 8, 15 }, { 8, 16 }, { 8, 16 }, { 6, 9 } };

// s as a number lo..hi: true and *v.
static bool number(const char *s, long lo, long hi, long *v)
{
    char *end;
    long n = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || n < lo || n > hi)
        return false;
    *v = n;
    return true;
}

// Parse s as kind into the theme's field: false when it's bad.
static bool parse(kind k, const char *s, wm_theme *t, size_t at)
{
    uint8_t *field = (uint8_t *)t + at;
    long v;
    switch (k) {
    case COLOR_OR_NONE:
        if (strcmp(s, "none") == 0) {
            *field = WM_THEME_NONE;
            return true;
        }
        /* fall through */
    case COLOR:
        if (!number(s, 0, 15, &v))
            return false;
        *field = (uint8_t)v;
        return true;
    case FONT:
        if (!number(s, 0, 4, &v))
            return false;
        *field = (uint8_t)v;
        return true;
    case YES_NO:
        if (strcmp(s, "yes") != 0 && strcmp(s, "no") != 0)
            return false;
        *(bool *)field = s[0] == 'y';
        return true;
    case PATTERN:
        for (size_t i = 0; i < sizeof patterns / sizeof patterns[0]; i++) {
            if (strcmp(s, patterns[i]) == 0) {
                *(wm_pattern *)((uint8_t *)t + at) = (wm_pattern)i;
                return true;
            }
        }
        return false;
    }
    return false;
}

void wm_theme_defaults(wm_theme *t)
{
    memset(t, 0, sizeof *t);
    for (size_t i = 0; i < KEYS; i++)
        parse(keys[i].kind, keys[i].dflt, t, keys[i].at);
}

int wm_theme_load(wm_theme_get_fn get, void *ctx, wm_theme *t, char *errors, size_t size)
{
    wm_theme_defaults(t);
    if (size > 0)
        errors[0] = '\0';
    int bad = 0;
    for (size_t i = 0; i < KEYS; i++) {
        char value[64];
        if (!get(ctx, keys[i].section, keys[i].key, value, sizeof value))
            continue;
        if (parse(keys[i].kind, value, t, keys[i].at))
            continue;
        bad++;
        size_t used = strlen(errors);
        if (used < size)
            snprintf(errors + used, size - used, "%s.%s = %s: %s; default %s used\n",
                     keys[i].section, keys[i].key, value, allowed[keys[i].kind], keys[i].dflt);
    }
    return bad;
}

int wm_theme_colors(const wm_theme *t, uint8_t *colors, int max)
{
    const uint8_t table[WM_COLOR_COUNT] = {
        [WM_COLOR_FACE] = t->ui_face,
        [WM_COLOR_TEXT] = t->ui_text,
        [WM_COLOR_TEXT_DISABLED] = t->menu_disabled,
        [WM_COLOR_EDGE] = t->edge,
        [WM_COLOR_BEVEL_LIGHT] = t->bevel == WM_THEME_NONE ? t->ui_face : t->bevel,
        [WM_COLOR_BEVEL_DARK] = t->ui_bevel_dark,
        [WM_COLOR_FIELD] = t->ui_field,
        [WM_COLOR_FIELD_TEXT] = t->ui_field_text,
        [WM_COLOR_HIGHLIGHT] = t->highlight,
        [WM_COLOR_HIGHLIGHT_TEXT] = t->highlight_text,
        [WM_COLOR_FOCUS] = t->ui_focus,
    };
    int n = max < WM_COLOR_COUNT ? max : WM_COLOR_COUNT;
    for (int i = 0; i < n; i++)
        colors[i] = table[i];
    return n < 0 ? 0 : n;
}

int wm_font_w(uint8_t font)
{
    return font_sizes[font < 5 ? font : 0][0];
}

int wm_font_h(uint8_t font)
{
    return font_sizes[font < 5 ? font : 0][1];
}

int wm_theme_bar_h(const wm_theme *t)
{
    int h = wm_font_h(t->font) + 4;
    int box = ART_CLOSE_BOX.h + 8;   // the title boxes (art sheet) keep 4 px around them
    return h > box ? h : box;
}

int wm_theme_row_h(const wm_theme *t)
{
    return wm_font_h(t->font) + 2;
}

int wm_theme_shadow_w(const wm_theme *t)
{
    return t->shadow == WM_THEME_NONE ? 0 : 2;
}

wm_bar_colors wm_theme_bar_colors(const wm_theme *t, bool maximized)
{
    if (maximized)
        return (wm_bar_colors){ t->title_focused, t->title_focused_text, t->menu, t->menu_text };
    return (wm_bar_colors){ t->bar, t->bar_text, t->highlight, t->highlight_text };
}
