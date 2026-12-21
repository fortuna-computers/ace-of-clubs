// ui_theme.h: text themes (task 18.7.1a): the colors, font, margin and spacing of a program's
// text view, kept in files and shared by every program. Not the Appearance themes of the Settings
// app (those style the whole system). Part of ACE_UI; needs no ui_init.
//
// A theme is a file NAME.conf with a [text] section in /sys/etc/textthemes (built in) or
// /sd/etc/textthemes (yours; a file named like a built-in one replaces it).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "ui_font.h"

#define UI_THEME_NAME_MAX 32   // up to 31 characters of [a-z0-9_-]

typedef struct {
    char name[UI_THEME_NAME_MAX];   // the file's name without ".conf"
    int bg, fg, link, link_off, heading, code_bg, dim, sel_bg, sel_fg;   // palette indices 0-15
                                    // (link_off: links the program does not follow, ui_view.h)
    int bold, italic;               // 0-15: drawn plain in that color; -1 ("none"): the real style
    char font[UI_FONT_NAME_MAX];    // a font name (ui_font.h)
    int margin;                     // 0-32 px around the text
    int spacing;                    // 0-8 px added between lines
} ui_text_theme;

// True for a valid theme name: 1-31 characters of [a-z0-9_-] (it is a file name).
bool ui_theme_name_ok(const char *name);

// Reads the keys of the [text] section of text over *t (what the text leaves out stays); other
// sections are ignored. A bad line (unknown key, bad value, no '=') is logged and skipped.
// Returns how many lines were skipped; t->name is not touched.
int ui_theme_parse(const char *text, ui_text_theme *t);

// Writes t as a theme file (a [text] section with every key). Returns the length, or -1 and
// ENOSPC when n is too small, EINVAL for NULL.
int ui_theme_format(const ui_text_theme *t, char *out, size_t n);

// The names of the built-in and your themes, sorted, no duplicates; at most max. Returns how many.
int ui_theme_list(char (*names)[UI_THEME_NAME_MAX], int max);

// True when a built-in theme has that name (yours may have the same name and shadow it).
bool ui_theme_is_builtin(const char *name);

// True when you have a theme file of that name (/sd), whether or not a built-in one has the
// same name: the themes ui_theme_delete can delete.
bool ui_theme_is_yours(const char *name);

// Loads a theme: /sd first, then /sys. 0, or -1 and ENOENT (neither file), EINVAL (bad name).
int ui_theme_load(const char *name, ui_text_theme *t);

// Writes /sd/etc/textthemes/<t->name>.conf, making the folders. 0, or -1 and EINVAL (bad
// name), ENODEV or EIO (no card, write error).
int ui_theme_save(const ui_text_theme *t);

// Deletes your theme of that name (a built-in one it shadowed shows again). 0, or -1 and EPERM
// (only a built-in one), ENOENT, EINVAL.
int ui_theme_delete(const char *name);

// The theme of a program: its setting <prog>.text_theme, or dflt when unset. A theme that is
// missing or broken falls back to dflt, then to the built-in "light" (then to the same values
// compiled in), each with a log line: the result is always usable. 0, or -1 and EINVAL (bad
// prog or dflt).
int ui_theme_for(const char *prog, const char *dflt, ui_text_theme *t);

// Stores name as <prog>.text_theme (ace_config_set). 0, or -1 and EINVAL or ace_config_set's errors.
int ui_theme_set_for(const char *prog, const char *name);
