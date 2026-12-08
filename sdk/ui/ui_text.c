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

// ---- Word wrap --------------------------------------------------------------------------

typedef struct {
    int (*measure)(void *ctx, const char *s, size_t n);
    void *ctx;
    int width;
    char *out;
    size_t o;
} wrapper;

static void emit(wrapper *r, const char *s, size_t n)
{
    memcpy(r->out + r->o, s, n);
    r->o += n;
}

// One paragraph (no \n inside): breaks at spaces, else between code points.
static void wrap_para(wrapper *r, const char *p, size_t len)
{
    size_t ls = 0;            // start of the current line
    size_t brk = 0, brk_end = 0;
    bool have_brk = false, prev_space = true;   // a leading run is no break point
    size_t i = 0;
    while (i < len) {
        size_t j = ui__utf8_next(p, i);
        if (j > len)
            j = len;
        if (p[i] == ' ') {
            if (!prev_space) {
                brk = i;
                have_brk = true;
            }
            brk_end = j;
            prev_space = true;
            i = j;
            continue;
        }
        if (i > ls && r->measure(r->ctx, p + ls, j - ls) > r->width) {
            if (have_brk) {
                emit(r, p + ls, brk - ls);
                ls = brk_end;
            } else {
                emit(r, p + ls, i - ls);
                ls = i;
            }
            emit(r, "\n", 1);
            have_brk = false;
            prev_space = ls == i;
            continue;   // look at the same character on the new line
        }
        prev_space = false;
        i = j;
    }
    emit(r, p + ls, len - ls);
}

char *ui__wrap(const char *text, int width,
               int (*measure)(void *ctx, const char *s, size_t n), void *ctx)
{
    size_t len = strlen(text);
    wrapper r = { measure, ctx, width, malloc(2 * len + 1), 0 };
    if (r.out == NULL)
        return NULL;
    for (const char *p = text;;) {
        const char *nl = strchr(p, '\n');
        wrap_para(&r, p, nl != NULL ? (size_t)(nl - p) : strlen(p));
        if (nl == NULL)
            break;
        emit(&r, "\n", 1);
        p = nl + 1;
    }
    r.out[r.o] = '\0';
    return r.out;
}
