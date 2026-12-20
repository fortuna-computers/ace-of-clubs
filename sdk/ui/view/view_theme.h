// view_theme.h: how a text theme (ui_theme.h) colors the document view's runs (18.7.1b).
// Pure: no drawing. Private to ui_view.c and its host test.
#pragma once

#include <stdbool.h>

#include "../ui_theme.h"

// The palette index a fragment with these style bits (view_internal.h UI_VIEW_*) is drawn in.
// First match wins: link, heading, alt text and dimmed (H4-H6 are headings), bold when the theme
// draws bold as a color, italic likewise, else the theme's text color.
int ui__view_style_color(const ui_text_theme *t, unsigned style);

// Whether the fragment is still drawn with the real style: bold by overstrike, italic by a
// slant. False when the theme turns that style into a color (its bold or italic key is set).
bool ui__view_style_real_bold(const ui_text_theme *t, unsigned style);
bool ui__view_style_real_italic(const ui_text_theme *t, unsigned style);
