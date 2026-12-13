// Widgets the Settings pages share (task 9.4f): a drop-down of palette colors,
// a color swatch and the desktop preview.
#pragma once

#include <stdbool.h>

#include "ui.h"

// A drop-down of "0".."15" (and "none" first when allow_none), or of the
// values 0..max for a font (sw_number_dropdown).
ui_widget *sw_color_dropdown(ui_widget *parent, int x, int y, int w, bool allow_none);
ui_widget *sw_number_dropdown(ui_widget *parent, int x, int y, int w, int max);
// The chosen item's text ("none", "7"): in buf, or "" when nothing is chosen.
void sw_dropdown_value(ui_widget *dd, char *buf, size_t size);
// Choose the item with this text, silently; none when the text isn't there.
void sw_dropdown_select(ui_widget *dd, const char *value);
// Put the items back for another kind of value (number dropdowns: 0..max).
void sw_number_items(ui_widget *dd, int max, bool allow_none);

// A small box filled with a color ("none": crossed out, NULL: empty).
ui_widget *sw_swatch_new(ui_widget *parent, int x, int y, int w, int h);
void sw_swatch_set(ui_widget *swatch, const char *color);

// The desktop as the WM paints it: a color and a pattern ("none", "dots",
// "checker") in the pattern's color. Any NULL: nothing drawn.
ui_widget *sw_preview_new(ui_widget *parent, int x, int y, int w, int h);
void sw_preview_set(ui_widget *preview, const char *color, const char *pattern,
                    const char *pattern_color);
