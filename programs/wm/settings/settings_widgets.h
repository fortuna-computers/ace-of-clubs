// Widgets the Settings pages share (task 9.4f): number drop-down, color strings
// and the desktop preview.
#pragma once

#include <stdbool.h>

#include "ui.h"

// A drop-down of the values 0..max (a font number).
ui_widget *sw_number_dropdown(ui_widget *parent, int x, int y, int w, int max);
// The chosen item's text ("none", "7"): in buf, or "" when nothing is chosen.
void sw_dropdown_value(ui_widget *dd, char *buf, size_t size);
// Choose the item with this text, silently; none when the text isn't there.
void sw_dropdown_select(ui_widget *dd, const char *value);
// Put the items back for another kind of value (number dropdowns: 0..max).
void sw_number_items(ui_widget *dd, int max);

// The model keeps colors as strings: "none", "7" or NULL/"" (nothing). The
// ui_color_dropdown_* and ui_swatch_* calls take -1, 7 and -2.
int sw_color_of(const char *s);
void sw_color_string(int color, char *buf, size_t size);

// The desktop as the WM paints it: a color and a pattern ("none", "dots",
// "checker") in the pattern's color. Any NULL: nothing drawn.
ui_widget *sw_preview_new(ui_widget *parent, int x, int y, int w, int h);
void sw_preview_set(ui_widget *preview, const char *color, const char *pattern,
                    const char *pattern_color);

// A stacked bar of memory parts with a title above and a legend below (the Memory page, task
// 9.28b): the parts fill the bar in order, scaled to `scale` bytes; colors are the card's palette
// indices, STX_MEM_FRAGMENTED (dots) or STX_MEM_FREE (black). The legend lists up to 6 parts in
// two columns. The widget copies what it is given and repaints once.
#include <ace/mem.h>
ui_widget *sw_stackbar_new(ui_widget *parent, int x, int y, int w, int h);
void sw_stackbar_set(ui_widget *bar, const char *title, const ace_mem_part_t *parts,
                     const int *colors, int n, size_t scale);
