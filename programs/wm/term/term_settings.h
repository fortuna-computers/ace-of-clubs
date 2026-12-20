// The terminal's settings (task 9.3c3): the [term] keys as one struct and the
// checks of what the user types. Pure C, host-tested
// (test/test_term_settings.c); the dialog is term_settings_ui.c.
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int cursor_color;    // 0-15
    int cursor_shape;    // UI_TERM_CURSOR_BLOCK / UNDERLINE / BAR (0-2)
    bool cursor_blink;
    int scrollback;      // lines, 0..TS_SCROLLBACK_MAX
} ts_config;

#define TS_SCROLLBACK_MAX 100000

extern const char *const ts_shape_names[];   // block, underline, bar, NULL
extern const char *const ts_yesno_names[];   // yes, no, NULL

// Parse a scrollback field: only digits, 0..TS_SCROLLBACK_MAX. 0, or -1.
int ts_parse_scrollback(const char *text, int *lines);

// The value written to [term] for each key (buf of at least 12 bytes).
void ts_format_int(int v, char *buf, size_t size);

// The key of the terminal's text theme (<key>.text_theme) from the command it runs: the base
// name of its path, only [a-z0-9_-] (anything else becomes '_'), at most 31 chars; "term" for
// the shell (cmd NULL) or a name with nothing left.
void ts_theme_key(const char *cmd, char *out, size_t size);
