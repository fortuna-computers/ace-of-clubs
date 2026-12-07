// The theme's keys, defaults and checks (wm_theme.h).
#include "wm_theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    COLOR,            // 0-15
    COLOR_OR_NONE,    // 0-15 or none
    PATTERN,          // none, dots, checker
    FONT,             // 0-4
} kind;

// Every key: its kind, where it goes, and its default (the card demo look,
// as /sys/etc/system.conf has it).
static const struct {
    const char *key;
    kind kind;
    size_t at;
    const char *dflt;
} keys[] = {
    { "desktop", COLOR, offsetof(wm_theme, desktop), "2" },
    { "desktop_pattern", PATTERN, offsetof(wm_theme, desktop_pattern), "dots" },
    { "desktop_pattern_color", COLOR, offsetof(wm_theme, desktop_pattern_color), "4" },
    { "font", FONT, offsetof(wm_theme, font), "0" },
    { "bar", COLOR, offsetof(wm_theme, bar), "15" },
    { "bar_text", COLOR, offsetof(wm_theme, bar_text), "0" },
    { "menu", COLOR, offsetof(wm_theme, menu), "15" },
    { "menu_text", COLOR, offsetof(wm_theme, menu_text), "0" },
    { "menu_disabled", COLOR, offsetof(wm_theme, menu_disabled), "5" },
    { "highlight", COLOR, offsetof(wm_theme, highlight), "3" },
    { "highlight_text", COLOR, offsetof(wm_theme, highlight_text), "15" },
    { "edge", COLOR, offsetof(wm_theme, edge), "0" },
    { "bevel", COLOR_OR_NONE, offsetof(wm_theme, bevel), "5" },
    { "shadow", COLOR_OR_NONE, offsetof(wm_theme, shadow), "0" },
    { "title", COLOR, offsetof(wm_theme, title), "15" },
    { "title_text", COLOR, offsetof(wm_theme, title_text), "0" },
    { "title_focused", COLOR, offsetof(wm_theme, title_focused), "3" },
    { "title_focused_text", COLOR, offsetof(wm_theme, title_focused_text), "15" },
};

#define KEYS (sizeof keys / sizeof keys[0])

static const char *const patterns[] = { "none", "dots", "checker" };

// What a kind allows, for the messages.
static const char *const allowed[] = {
    [COLOR] = "not a color 0-15",
    [COLOR_OR_NONE] = "not a color 0-15 or none",
    [PATTERN] = "not none, dots or checker",
    [FONT] = "not a font 0-4",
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
        if (!get(ctx, keys[i].key, value, sizeof value))
            continue;
        if (parse(keys[i].kind, value, t, keys[i].at))
            continue;
        bad++;
        size_t used = strlen(errors);
        if (used < size)
            snprintf(errors + used, size - used, "wm.%s = %s: %s; default %s used\n", keys[i].key,
                     value, allowed[keys[i].kind], keys[i].dflt);
    }
    return bad;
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
    return wm_font_h(t->font) + 4;
}

int wm_theme_row_h(const wm_theme *t)
{
    return wm_font_h(t->font) + 2;
}

int wm_theme_shadow_w(const wm_theme *t)
{
    return t->shadow == WM_THEME_NONE ? 0 : 2;
}
