// ui_font.h: font names for the widget library (task 18.5.2b). A font name is "0".."4" (a
// built-in font) or the path of an .fvf file (doc/developer/formats.md, "FVF fonts"). Part of
// ACE_UI; ui_widget_set_font takes the slots these functions give.
#pragma once

#include <stddef.h>

#define UI_FONT_NAME_MAX 128

// The slot to pass to ui_widget_set_font for a name: the built-in number, or a card font slot
// (8-15) holding the file, uploaded on the first call for that path and kept until
// ui_exit (and uploaded again after UI_LOST). -1 and errno: ENOENT/EACCES (the file),
// EINVAL (not an FVF file, a bad header, or a name that is neither "0".."4" nor an absolute
// path), ENOSPC (no free font slot), ENOMEM (the card has no room). Callers fall back to 0
// and log the name and the error. Needs ui_init.
int ui_font_load(const char *name);

// The cell size of a slot, built in (0-4) or loaded: 0; or -1 and EINVAL.
int ui_font_cell(int slot, int *cell_w, int *cell_h);

// A short name for lists: "Fortuna 7x14" for "0"; for a file, its base name without ".fvf"
// and with a capital, plus its size when the name does not end with it ("terminus-10x20" is
// "Terminus 10x20"). Truncated to fit n bytes. 0, or -1 and EINVAL (NULL, n 0).
int ui_font_display_name(const char *name, char *out, size_t n);

// The names the font dialog lists: the five built-in fonts, then /sys/fonts/*.fvf, then
// /sd/fonts/*.fvf, each folder sorted by name. Fills at most max names; returns how many.
int ui_font_list(char (*names)[UI_FONT_NAME_MAX], int max);
