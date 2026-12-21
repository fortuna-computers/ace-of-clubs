// Text theme editor (task 18.7.1c), opened by the theme dialog's Edit...: a color drop-down
// for each color key, the font (through the font dialog), margin and spacing, and a live
// preview. It works on a copy; only Save and Save as... write a file and end it with OK.
#include "ui_internal.h"
#include "view_themedlg.h"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_view.h"

#define COLS 2
#define PREVIEW_LINES 9

// The color keys, in the order of the two columns (fill columns first); bold and italic also
// take "none".
static const struct {
    const char *label;
    size_t off;
    bool none;
} keys[] = {
    { "Background",     offsetof(ui_text_theme, bg),      false },
    { "Text",           offsetof(ui_text_theme, fg),      false },
    { "Link",           offsetof(ui_text_theme, link),    false },
    { "Inactive link",  offsetof(ui_text_theme, link_off), false },
    { "Heading",        offsetof(ui_text_theme, heading), false },
    { "Code background", offsetof(ui_text_theme, code_bg), false },
    { "Dim",            offsetof(ui_text_theme, dim),     false },
    { "Selection",      offsetof(ui_text_theme, sel_bg),  false },
    { "Selection text", offsetof(ui_text_theme, sel_fg),  false },
    { "Bold",           offsetof(ui_text_theme, bold),    true },
    { "Italic",         offsetof(ui_text_theme, italic),  true },
};
#define NKEYS ((int)(sizeof keys / sizeof keys[0]))
#define PER_COL ((NKEYS + COLS - 1) / COLS)

struct state {
    ui_window *dlg;
    ui_text_theme t;
    ui_widget *dd[NKEYS], *font_label, *margin, *spacing, *preview, *save;
};

static int *key_value(struct state *st, int i)
{
    return (int *)((char *)&st->t + keys[i].off);
}

// The margin and spacing fields hold a number in range, or nothing usable yet.
static bool read_fields(struct state *st, int *margin, int *spacing)
{
    return ui__theme_int(ui_widget_text(st->margin), 0, 32, margin) == 0 &&
           ui__theme_int(ui_widget_text(st->spacing), 0, 8, spacing) == 0;
}

static void refresh(struct state *st)
{
    ui_view_set_theme(st->preview, &st->t);
    ui_widget_invalidate(st->preview);
}

static void on_color(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    struct state *st = user;
    for (int i = 0; i < NKEYS; i++) {
        if (st->dd[i] != dd)
            continue;
        int c = ui_color_dropdown_color(dd);
        if (c >= -1)
            *key_value(st, i) = c;
    }
    refresh(st);
}

// A number typed: it takes effect when it is in range, and a bad one leaves the last good one.
static void on_number(ui_widget *field, int event, void *arg, void *user)
{
    (void)field, (void)event, (void)arg;
    struct state *st = user;
    int m, s;
    if (ui__theme_int(ui_widget_text(st->margin), 0, 32, &m) == 0)
        st->t.margin = m;
    if (ui__theme_int(ui_widget_text(st->spacing), 0, 8, &s) == 0)
        st->t.spacing = s;
    refresh(st);
}

static void show_font(struct state *st)
{
    char text[UI_FONT_NAME_MAX + 16];
    ui_font_display_name(st->t.font, text, sizeof text);
    ui_widget_set_text(st->font_label, text);
}

static void on_font(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    char font[UI_FONT_NAME_MAX];
    snprintf(font, sizeof font, "%s", st->t.font);
    if (ui_font_dialog_run(st->dlg, "Theme Font", font, sizeof font) != UI_ID_OK)
        return;
    snprintf(st->t.font, sizeof st->t.font, "%s", font);
    show_font(st);
    refresh(st);
}

// Before a save: the number fields must be good.
static bool commit(struct state *st)
{
    int m, s;
    if (!read_fields(st, &m, &s)) {
        ui_message_box_run(st->dlg, "Theme", "Margin is a number from 0 to 32 and spacing from 0 to 8.",
                           UI_MB_OK | UI_MB_WARNING);
        return false;
    }
    st->t.margin = m;
    st->t.spacing = s;
    return true;
}

static void on_save(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    if (!commit(st))
        return;
    if (ui_theme_save(&st->t) < 0) {
        char m[96];
        snprintf(m, sizeof m, "Could not save \"%s\": %s", st->t.name, strerror(errno));
        ui_message_box_run(st->dlg, "Theme", m, UI_MB_OK | UI_MB_WARNING);
        return;
    }
    ui_dialog_end(st->dlg, UI_ID_OK);
}

static void on_save_as(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    if (commit(st) && ui__theme_save_as(st->dlg, &st->t) == UI_ID_OK)
        ui_dialog_end(st->dlg, UI_ID_OK);
}

static ui_widget *add_button(struct state *st, const char *label, int x, int y, int w, int h, ui_cb cb)
{
    ui_widget *b = ui_button_new(st->dlg, x, y, w, h, label);
    if (b == NULL || ui_on(b, UI_CLICKED, cb, st) < 0)
        return NULL;
    return b;
}

static ui_widget *number_field(struct state *st, int x, int y, int w, int h, int value)
{
    ui_widget *f = ui_field_new(st->dlg, x, y, w, h);
    char text[8];
    snprintf(text, sizeof text, "%d", value);
    if (f == NULL || ui_field_set_max_length(f, 3) < 0 || ui_widget_set_text(f, text) < 0 ||
        ui_on(f, UI_CHANGED, on_number, st) < 0)
        return NULL;
    return f;
}

static bool build(struct state *st, int cw, int ch, int w, int h, ui_widget **cancel_out)
{
    int rh = ch + 10, lab_w = 15 * cw, dd_w = 13 * cw;
    int col_w = lab_w + dd_w + UI_BOX_GAP;
    int y0 = UI_BOX_MARGIN;
    for (int i = 0; i < NKEYS; i++) {
        int x = UI_BOX_MARGIN + (i / PER_COL) * (col_w + UI_BOX_MARGIN);
        int y = y0 + (i % PER_COL) * rh;
        if (ui_label_new(st->dlg, x, y + 4, lab_w, ch, keys[i].label) == NULL)
            return false;
        ui_widget *dd = ui_color_dropdown_new(st->dlg, x + lab_w, y, dd_w, keys[i].none);
        if (dd == NULL || ui_color_dropdown_select(dd, *key_value(st, i)) < 0 || ui_on(dd, UI_CHANGED, on_color, st) < 0)
            return false;
        st->dd[i] = dd;
    }
    int y = y0 + PER_COL * rh + 4;
    int fw = 7 * cw, bw = 9 * cw;
    st->font_label = ui_label_new(st->dlg, UI_BOX_MARGIN + 6 * cw, y + 4, 0, ch, "");
    ui_widget *fb = add_button(st, "Font...", w - UI_BOX_MARGIN - bw, y, bw, ch + 8, on_font);
    if (ui_label_new(st->dlg, UI_BOX_MARGIN, y + 4, 0, ch, "Font:") == NULL || st->font_label == NULL || fb == NULL)
        return false;
    show_font(st);
    y += rh;
    if (ui_label_new(st->dlg, UI_BOX_MARGIN, y + 4, 0, ch, "Margin:") == NULL)
        return false;
    st->margin = number_field(st, UI_BOX_MARGIN + 8 * cw, y, fw, ch + 8, st->t.margin);
    if (ui_label_new(st->dlg, UI_BOX_MARGIN + 8 * cw + fw + 2 * cw, y + 4, 0, ch, "Spacing:") == NULL)
        return false;
    st->spacing = number_field(st, UI_BOX_MARGIN + 8 * cw + fw + 11 * cw, y, fw, ch + 8, st->t.spacing);
    if (st->margin == NULL || st->spacing == NULL)
        return false;
    y += rh + 2;
    int ph = PREVIEW_LINES * ch;
    st->preview = ui__theme_preview_new(st->dlg, UI_BOX_MARGIN, y, w - 2 * UI_BOX_MARGIN, ph);
    if (st->preview == NULL)
        return false;
    refresh(st);

    static const char *const labels[3] = { "Save", "Save as...", "Cancel" };
    int bbw = ui__box_button_w(labels, 3, cw), bh = ch + 8;
    int by = h - UI_BOX_MARGIN - bh, x = w - UI_BOX_MARGIN - 3 * bbw - 2 * UI_BOX_GAP;
    st->save = add_button(st, "Save", x, by, bbw, bh, on_save);
    ui_widget *sa = add_button(st, "Save as...", x + bbw + UI_BOX_GAP, by, bbw, bh, on_save_as);
    *cancel_out = ui__box_button(st->dlg, "Cancel", UI_ID_CANCEL, x + 2 * (bbw + UI_BOX_GAP), by, bbw, bh);
    if (st->save == NULL || sa == NULL || *cancel_out == NULL)
        return false;
    ui_widget_enable(st->save, ui_theme_is_yours(st->t.name));   // a built-in theme is never overwritten
    ui_window_set_default(st->dlg, ui_widget_enabled(st->save) ? st->save : sa);
    return true;
}

int ui__theme_edit_run(ui_window *owner, ui_text_theme *t)
{
    struct state *st = calloc(1, sizeof *st);
    if (st == NULL)
        return ui__fail("ui_theme_dialog", ENOMEM, "no memory for the theme editor");
    st->t = *t;
    int cw = 7, ch = 14;
    ui__font_cell(0, &cw, &ch);
    int rh = ch + 10;
    int w = 2 * (15 * cw + 13 * cw + UI_BOX_GAP) + 3 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + (PER_COL + 2) * rh + 4 + 2 + PREVIEW_LINES * ch + UI_BOX_GAP + ch + 8 + UI_BOX_MARGIN;
    char title[UI_THEME_NAME_MAX + 16];
    snprintf(title, sizeof title, "Theme: %s", t->name);
    st->dlg = ui_dialog_new(owner, title, w, h, 0);
    ui_widget *cancel = NULL;
    int result = -1;
    if (st->dlg != NULL && build(st, cw, ch, w, h, &cancel)) {
        ui_window_set_cancel(st->dlg, cancel);
        result = ui_dialog_run(st->dlg);
        if (result == UI_ID_OK)
            *t = st->t;
    } else {
        int err = errno;
        if (st->dlg != NULL)
            ui_widget_destroy(st->dlg);
        errno = err;
    }
    int err = errno;
    free(st);
    errno = err;
    return result;
}
