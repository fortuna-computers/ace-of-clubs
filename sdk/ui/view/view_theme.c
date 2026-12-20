// view_theme.c: the theme's color for a run's style (view_theme.h).
#include "view_internal.h"
#include "view_theme.h"

int ui__view_style_color(const ui_text_theme *t, unsigned style)
{
    if (style & UI_VIEW_LINK)
        return t->link;
    if (style & UI_VIEW_HEAD)
        return t->heading;
    if (style & UI_VIEW_DIM)
        return t->dim;
    if ((style & UI_VIEW_BOLD) && t->bold >= 0)
        return t->bold;
    if ((style & UI_VIEW_ITALIC) && t->italic >= 0)
        return t->italic;
    return t->fg;
}

bool ui__view_style_real_bold(const ui_text_theme *t, unsigned style)
{
    return (style & UI_VIEW_BOLD) && t->bold < 0;
}

bool ui__view_style_real_italic(const ui_text_theme *t, unsigned style)
{
    return (style & UI_VIEW_ITALIC) && t->italic < 0;
}
