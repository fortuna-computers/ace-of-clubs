// The terminal's settings (task 9.3c3): the [term] keys as one struct, the
// color schemes and the checks of what the user types. Pure C, host-tested
// (test/test_term_settings.c); the dialog is term_settings_ui.c.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TS_FONT_MAX 128   // = UI_FONT_NAME_MAX

typedef struct {
    char font[TS_FONT_MAX];   // a font name (ui_font.h): "0".."4" or the path of an .fvf file
    int fg, bg;          // card palette 0-15
    int cursor_color;    // 0-15
    int cursor_shape;    // UI_TERM_CURSOR_BLOCK / UNDERLINE / BAR (0-2)
    bool cursor_blink;
    int scrollback;      // lines, 0..TS_SCROLLBACK_MAX
    int inset_h, inset_v;   // empty space around the text: chars each side, lines top and bottom
} ts_config;

#define TS_SCROLLBACK_MAX 100000
#define TS_INSET_MAX 20

typedef struct {
    const char *name;
    int fg, bg, cursor;
} ts_scheme;

#define TS_SCHEMES 4
#define TS_CUSTOM TS_SCHEMES            // ts_scheme_find: no scheme matches
extern const ts_scheme ts_schemes[TS_SCHEMES];
extern const char *const ts_shape_names[];   // block, underline, bar, NULL
extern const char *const ts_yesno_names[];   // yes, no, NULL

// The scheme with these colors, or TS_CUSTOM.
int ts_scheme_find(int fg, int bg, int cursor);

// Parse a scrollback field: only digits, 0..TS_SCROLLBACK_MAX. 0, or -1.
int ts_parse_scrollback(const char *text, int *lines);

// Parse an inset field: only digits, 0..TS_INSET_MAX. 0, or -1.
int ts_parse_inset(const char *text, int *cells);

// The value written to [term] for each key (buf of at least 12 bytes).
void ts_format_int(int v, char *buf, size_t size);
