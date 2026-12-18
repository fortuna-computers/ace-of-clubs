// Label (task 9.2.2): static text on the window's face.
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

typedef struct {
    int align;
} label;

static bool l_same_text(ui_widget *w, void *arg)
{
    return w->text != NULL && strcmp(w->text, ((ui_set_text *)arg)->text) == 0;
}

static int label_proc(ui_widget *w, int msg, void *arg)
{
    label *l = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->h = ui__text_extent(w, ui_widget_text(w), &s->w) * ui_font_height(w);
        return 1;
    }
    case UI_MSG_PAINT: {
        // Transparent: the parent painted what lies behind.
        int fg = ui_color(ui_widget_enabled(w) ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED);
        ui__draw_lines(w, ui_widget_text(w), 0, 0, w->w, l->align, fg);
        return 1;
    }
    case UI_MSG_SET_TEXT:
        // The same text changes nothing: no repaint of the window behind (16.47).
        if (l_same_text(w, arg))
            return 1;
        // Transparent: the old text sits on the parent's paint, so the parent
        // must repaint the old area too. The label's own dirty area alone
        // would draw the new text over the old one.
        ui__invalidate_behind(w);
        return ui_default_proc(w, msg, arg);
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_label_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    return ui__text_widget_new("ui_label_new", parent, label_proc, x, y, w, h, text,
                               sizeof(label), 0);
}

int ui_label_set_align(ui_widget *w, int align)
{
    if (!ui__alive(w, "ui_label_set_align"))
        return -1;
    if (w->proc != label_proc)
        return ui__fail("ui_label_set_align", EINVAL, "not a label");
    if (align < UI_ALIGN_LEFT || align > UI_ALIGN_RIGHT)
        return ui__fail("ui_label_set_align", EINVAL, "alignment %d", align);
    ((label *)w->data)->align = align;
    ui__invalidate_behind(w);   // transparent: the old text sits on the parent's paint
    return 0;
}
