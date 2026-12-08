// Message box (ui.h, task 9.2.12b) and what it shares with the input box:
// the text wrap, the buttons that end a dialog, the private tag child.
// A box is a plain dialog (ui_dialog_new) filled with a label, buttons and
// an icon widget; every button's click ends it with that button's result.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define ICON 32
#define ICON_GAP 12
#define MIN_TEXT_CELLS 10

// Palette indices (the card's: bit 3 red, bits 2-1 green, bit 0 blue).
enum { C_BLACK = 0, C_BLUE = 1, C_RED = 8, C_YELLOW = 14, C_WHITE = 15 };

// ---- Shared by both boxes ---------------------------------------------------------

static int measure_cells(void *ctx, const char *s, size_t n)
{
    int chars = 0;
    for (size_t i = 0; i < n; i++)
        chars += ((unsigned char)s[i] & 0xC0) != 0x80;
    return chars * *(int *)ctx;
}

char *ui__box_wrap(const char *text, int cw, int max_px, int *lines, int *widest)
{
    if (max_px < MIN_TEXT_CELLS * cw)
        max_px = MIN_TEXT_CELLS * cw;
    char *wrapped = ui__wrap(text, max_px, measure_cells, &cw);
    if (wrapped == NULL) {
        ui__fail("ui_message_box", ENOMEM, "out of memory");
        return NULL;
    }
    *lines = 0;
    *widest = 0;
    for (const char *p = wrapped, *next; *wrapped != '\0' && p != NULL; p = next) {
        const char *nl = strchr(p, '\n');
        size_t len = nl != NULL ? (size_t)(nl - p) : strlen(p);
        next = nl != NULL ? nl + 1 : NULL;
        int px = measure_cells(&cw, p, len);
        *widest = px > *widest ? px : *widest;
        (*lines)++;
    }
    return wrapped;
}

int ui__box_max_width(void)
{
    int sw = 640, sh;
    if (!ui__screen_size(&sw, &sh))
        sw = 640;
    return 2 * sw / 3 - 2 * UI_BOX_MARGIN;
}

int ui__box_button_w(const char *const *labels, int n, int cw)
{
    int w = 64;
    for (int i = 0; i < n; i++) {
        int fit = (int)ui__utf8_count(labels[i]) * cw + 24;   // the button's own fit
        w = fit > w ? fit : w;
    }
    return w;
}

static void on_button(ui_widget *w, int event, void *arg, void *id)
{
    (void)event, (void)arg;
    ui_dialog_end(ui__root(w), (int)(intptr_t)id);
}

ui_widget *ui__box_button(ui_window *dlg, const char *label, int id, int x, int y, int w, int h)
{
    ui_widget *b = ui_button_new(dlg, x, y, w, h, label);
    if (b != NULL)
        ui_on(b, UI_CLICKED, on_button, (void *)(intptr_t)id);
    return b;
}

// The tag: a 0x0 child that never paints; its data is the field (or NULL).
static int tag_proc(ui_widget *w, int msg, void *arg)
{
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui__box_tag_new(ui_window *dlg, ui_widget *field)
{
    ui_widget *t = ui_widget_new(dlg, tag_proc, 0, 0, 0, 0, sizeof(ui_widget *));
    if (t != NULL)
        *(ui_widget **)ui_widget_data(t) = field;
    return t;
}

ui_widget *ui__box_tag_field(ui_window *dlg)
{
    ui_widget *t = dlg->first;
    return t != NULL && t->proc == tag_proc ? *(ui_widget **)t->data : NULL;
}

// ---- Icons --------------------------------------------------------------------

static int icon_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    switch (*(int *)ui_widget_data(w)) {
    case UI_MB_INFO:
        ui_draw_circle(w, 16, 16, 15, C_BLUE, true);
        ui_draw_rect(w, 14, 7, 4, 4, C_WHITE, true);
        ui_draw_rect(w, 14, 13, 4, 12, C_WHITE, true);
        break;
    case UI_MB_QUESTION:
        ui_draw_circle(w, 16, 16, 15, C_BLUE, true);
        ui_draw_text(w, 12, 8, "?", C_WHITE, -1);
        break;
    case UI_MB_WARNING: {
        static const int tri[3][2] = { { 16, 1 }, { 31, 30 }, { 1, 30 } };
        ui__draw_polygon(w, tri, 3, C_YELLOW, true);
        ui__draw_polygon(w, tri, 3, C_BLACK, false);
        ui_draw_rect(w, 14, 11, 4, 11, C_BLACK, true);
        ui_draw_rect(w, 14, 24, 4, 3, C_BLACK, true);
        break;
    }
    case UI_MB_ERROR:
        ui_draw_circle(w, 16, 16, 15, C_RED, true);
        for (int d = -1; d <= 1; d++) {   // two thick diagonals
            ui_draw_line(w, 9 + d, 9, 23 + d, 23, C_WHITE);
            ui_draw_line(w, 23 + d, 9, 9 + d, 23, C_WHITE);
        }
        break;
    }
    return 1;
}

// ---- Message box --------------------------------------------------------------

typedef struct {
    const char *label;
    int id;
} button_def;

static const struct {
    int n;
    button_def b[3];
    int cancel;   // the index Esc and the close box act as
} sets[] = {
    [UI_MB_OK] = { 1, { { "OK", UI_ID_OK } }, 0 },
    [UI_MB_OK_CANCEL] = { 2, { { "OK", UI_ID_OK }, { "Cancel", UI_ID_CANCEL } }, 1 },
    [UI_MB_YES_NO] = { 2, { { "Yes", UI_ID_YES }, { "No", UI_ID_NO } }, 1 },
    [UI_MB_YES_NO_CANCEL] = { 3, { { "Yes", UI_ID_YES }, { "No", UI_ID_NO },
                                   { "Cancel", UI_ID_CANCEL } }, 2 },
};

static void on_close(ui_widget *w, int event, void *arg, void *id)
{
    (void)event, (void)arg;
    ui_dialog_end(w, (int)(intptr_t)id);
}

ui_window *ui_message_box(ui_window *owner, const char *title, const char *text,
                          unsigned flags, ui_cb cb, void *user)
{
    const char *fn = "ui_message_box";
    if (text == NULL || !ui__utf8_valid(text)) {
        ui__fail(fn, EINVAL, "%s", text == NULL ? "no text (NULL)" : "invalid UTF-8");
        return NULL;
    }
    unsigned icon = flags & 0x70, set = flags & 0x3, def = flags & 0x300;
    if ((flags & ~0x373u) != 0 || icon > UI_MB_QUESTION || def == 0x300) {
        ui__fail(fn, EINVAL, "flags 0x%x", flags);
        return NULL;
    }
    int n = sets[set].n;
    int pick = def == UI_MB_DEFAULT2 ? 1 : def == UI_MB_DEFAULT3 ? 2 : 0;
    if (pick >= n) {
        ui__fail(fn, EINVAL, "default button %d of %d", pick + 1, n);
        return NULL;
    }

    int cw = 7, ch = 14;   // the window's font: 0
    ui__font_cell(0, &cw, &ch);
    int lead = icon != 0 ? ICON + ICON_GAP : 0;
    int lines, widest;
    char *wrapped = ui__box_wrap(text, cw, ui__box_max_width() - lead, &lines, &widest);
    if (wrapped == NULL)
        return NULL;

    const char *labels[3];
    for (int i = 0; i < n; i++)
        labels[i] = sets[set].b[i].label;
    int bw = ui__box_button_w(labels, n, cw), bh = ch + 8;
    int row_w = n * bw + (n - 1) * UI_BOX_GAP;
    int content_w = lead + widest;
    int content_h = lines * ch > (icon != 0 ? ICON : 0) ? lines * ch : (icon != 0 ? ICON : 0);
    int w = (content_w > row_w ? content_w : row_w) + 2 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + content_h + UI_BOX_GAP + bh + UI_BOX_MARGIN;

    ui_window *box = ui_dialog_new(owner, title, w, h, 0);
    if (box == NULL) {
        free(wrapped);
        return NULL;
    }
    int x0 = (w - content_w) / 2;
    bool ok = ui__box_tag_new(box, NULL) != NULL;
    if (ok && icon != 0) {
        ui_widget *ic = ui_widget_new(box, icon_proc, x0, UI_BOX_MARGIN, ICON, ICON, sizeof(int));
        ok = ic != NULL;
        if (ok) {
            *(int *)ui_widget_data(ic) = (int)icon;
            ui_widget_set_font(ic, 2);   // the "?" of the question icon
        }
    }
    if (ok && lines > 0)
        ok = ui_label_new(box, x0 + lead, UI_BOX_MARGIN, widest, lines * ch, wrapped) != NULL;
    free(wrapped);
    ui_widget *def_btn = NULL, *cancel_btn = NULL;
    int by = h - UI_BOX_MARGIN - bh;
    for (int i = 0; ok && i < n; i++) {
        ui_widget *b = ui__box_button(box, sets[set].b[i].label, sets[set].b[i].id,
                                      (w - row_w) / 2 + i * (bw + UI_BOX_GAP), by, bw, bh);
        ok = b != NULL;
        if (i == pick)
            def_btn = b;
        if (i == sets[set].cancel)
            cancel_btn = b;
    }
    if (ok) {
        ui_on(box, UI_CLOSE, on_close, (void *)(intptr_t)sets[set].b[sets[set].cancel].id);
        ui_window_set_default(box, def_btn);
        ui_window_set_cancel(box, cancel_btn);
        ui_widget_focus(def_btn);
        if (cb != NULL)
            ok = ui_on(box, UI_DIALOG_DONE, cb, user) == 0;
    }
    if (!ok) {
        int err = errno;
        ui_widget_destroy(box);
        errno = err;
        return NULL;
    }
    return box;
}

int ui_message_box_run(ui_window *owner, const char *title, const char *text, unsigned flags)
{
    ui_window *box = ui_message_box(owner, title, text, flags, NULL, NULL);
    return box != NULL ? ui_dialog_run(box) : -1;
}
