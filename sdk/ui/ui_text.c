// The generic text of widgets (ui.h: ui_widget_set_text), auto size and
// the multi-line helpers the label and the button share.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int ui_widget_set_text(ui_widget *w, const char *utf8)
{
    if (!ui__alive(w, "ui_widget_set_text"))
        return -1;
    if (utf8 == NULL)
        return ui__fail("ui_widget_set_text", EINVAL, "no text (NULL)");
    if (!ui__utf8_valid(utf8))
        return ui__fail("ui_widget_set_text", EINVAL, "invalid UTF-8");
    ui_set_text st = { .text = utf8 };
    ui__send(w, UI_MSG_SET_TEXT, &st);
    if (st.error != 0)
        return ui__fail("ui_widget_set_text", st.error, "the widget refused the text: %s",
                        strerror(st.error));
    return 0;
}

const char *ui_widget_text(ui_widget *w)
{
    if (!ui__valid(w, "ui_widget_text") || w->text == NULL)
        return "";
    return w->text;
}

void ui__refit(ui_widget *w)
{
    if (!w->auto_w && !w->auto_h)
        return;
    ui_size s = { w->w, w->h };
    ui__send(w, UI_MSG_FIT, &s);
    int nw = w->auto_w ? s.w : w->w, nh = w->auto_h ? s.h : w->h;
    if (nw < 0 || nh < 0 || (nw == w->w && nh == w->h))
        return;
    ui__place(w, w->x, w->y, nw, nh);
}

ui_widget *ui__text_widget_new(const char *fn, ui_widget *parent, ui_proc proc, int x, int y,
                               int w, int h, const char *text, size_t data_size,
                               unsigned flags)
{
    if (text == NULL)
        text = "";
    if (!ui__utf8_valid(text)) {
        ui__fail(fn, EINVAL, "invalid UTF-8");
        return NULL;
    }
    ui_widget *n = ui_widget_new(parent, proc, x, y, w, h, data_size);
    if (n == NULL)
        return NULL;
    n->text = strdup(text);
    if (n->text == NULL) {
        ui__fail(fn, ENOMEM, "out of memory");
        ui_widget_destroy(n);
        return NULL;
    }
    n->auto_w = w == 0;
    n->auto_h = h == 0;
    n->flags = flags;
    ui__refit(n);
    ui_widget_invalidate(n);
    return n;
}

// The line starting at p: its length; *next is where the next one starts
// (NULL after the last).
static size_t line_of(const char *p, const char **next)
{
    const char *nl = strchr(p, '\n');
    *next = nl != NULL ? nl + 1 : NULL;
    return nl != NULL ? (size_t)(nl - p) : strlen(p);
}

// A NUL-ended copy of the first len bytes (the kernel exports no strndup).
static char *copy_n(const char *p, size_t len)
{
    char *c = malloc(len + 1);
    if (c != NULL) {
        memcpy(c, p, len);
        c[len] = '\0';
    }
    return c;
}

// Pixel width of the first len bytes of a line.
static int width_of(ui_widget *w, const char *p, size_t len)
{
    char *copy = copy_n(p, len);
    if (copy == NULL)
        return 0;
    int px = ui_text_width(w, copy);
    free(copy);
    return px;
}

int ui__text_extent(ui_widget *w, const char *text, int *width)
{
    int lines = 0, widest = 0;
    for (const char *p = text, *next; *text != '\0' && p != NULL; p = next) {
        size_t len = line_of(p, &next);
        int px = width_of(w, p, len);
        widest = px > widest ? px : widest;
        lines++;
    }
    if (width != NULL)
        *width = widest;
    return lines;
}

void ui__draw_lines(ui_widget *w, const char *text, int x, int y, int width, int align, int fg)
{
    int fh = ui_font_height(w);
    int i = 0;
    for (const char *p = text, *next; *text != '\0' && p != NULL; p = next, i++) {
        size_t len = line_of(p, &next);
        char *copy = copy_n(p, len);
        if (copy == NULL)
            return;
        int px = ui_text_width(w, copy);
        int lx = align == 1 ? x + (width - px) / 2 : align == 2 ? x + width - px : x;
        ui_draw_text(w, lx, y + i * fh, copy, fg, -1);
        free(copy);
    }
}
