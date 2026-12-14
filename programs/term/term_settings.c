#include "term_settings.h"

#include <stdio.h>

// Andre's table (DECISIONS "Terminal settings (9.3c)").
const ts_scheme ts_schemes[TS_SCHEMES] = {
    { "White on black", 15, 0, 6 },
    { "Black on white", 0, 15, 3 },
    { "Green phosphor", 6, 0, 6 },
    { "Amber", 12, 0, 14 },
};

const char *const ts_font_names[5] = { "Fortuna 7x14", "Toshiba 8x15", "VGA 8x16", "IBM 8x16", "Tiny5 6x9" };
const char *const ts_shape_names[] = { "block", "underline", "bar", NULL };
const char *const ts_yesno_names[] = { "yes", "no", NULL };

int ts_scheme_find(int fg, int bg, int cursor)
{
    for (int i = 0; i < TS_SCHEMES; i++)
        if (ts_schemes[i].fg == fg && ts_schemes[i].bg == bg && ts_schemes[i].cursor == cursor)
            return i;
    return TS_CUSTOM;
}

int ts_parse_scrollback(const char *text, int *lines)
{
    if (text == NULL || text[0] == '\0')
        return -1;
    long v = 0;
    for (const char *p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        v = v * 10 + (*p - '0');
        if (v > TS_SCROLLBACK_MAX)
            return -1;
    }
    *lines = (int)v;
    return 0;
}

void ts_format_int(int v, char *buf, size_t size)
{
    snprintf(buf, size, "%d", v);
}
