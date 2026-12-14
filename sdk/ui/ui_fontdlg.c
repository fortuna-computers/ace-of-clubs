// Font dialog (ui.h, task 9.2.20): a list of the card's built-in fonts, a
// preview of sample text in the selected one, OK and Cancel. Built like the
// input box (ui_inputbox.c) and sharing its helpers.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>

#define NFONTS 5
#define LIST_CELLS 22
#define LIST_ROWS 6

// Index = card font slot (doc/protocol.md); sizes come from ui__font_cell.
static const char *const names[NFONTS] = {
    "Fortuna 7x14", "Toshiba 8x15", "VGA 8x16", "IBM 8x16", "Tiny5 6x9",
};

static const char sample[] = "The quick brown fox jumps over the lazy dog\n0123456789 ({[<>]}) !?";
#define SAMPLE_CHARS 43   // the longer line of the sample

// The tag: a 0x0 child that never paints; its data is the list. Its own proc
// (not the boxes' tag) so the other boxes' readers say "not my kind".
static int tag_proc(ui_widget *w, int msg, void *arg)
{
    return ui_default_proc(w, msg, arg);
}

static ui_widget *dialog_list(ui_window *dlg)
{
    ui_widget *t = dlg->first;
    return t != NULL && t->proc == tag_proc ? *(ui_widget **)t->data : NULL;
}

// The preview label follows the pick: the label's address is the list's user.
static void on_pick(ui_widget *list, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    int row = ui_list_selected(list);
    if (row < 0)
        return;
    ui_widget *label = user;
    ui_widget_set_font(label, (int)ui_list_data(list, row));
    ui_widget_invalidate(label);
}

ui_window *ui_font_dialog(ui_window *owner, const char *title, int initial, ui_cb cb, void *user)
{
    const char *fn = "ui_font_dialog";
    if (initial < 0 || initial >= NFONTS) {
        ui__fail(fn, EINVAL, "font %d", initial);
        return NULL;
    }
    if (title == NULL)
        title = "Font";

    int cw = 7, ch = 14;   // the dialog's own font: 0
    ui__font_cell(0, &cw, &ch);
    int maxw = 0, maxh = 0;   // the largest cell over the fonts: the preview is sized for it
    for (int s = 0; s < NFONTS; s++) {
        int w = 0, h = 0;
        if (ui__font_cell(s, &w, &h)) {
            maxw = w > maxw ? w : maxw;
            maxh = h > maxh ? h : maxh;
        }
    }
    static const char *const labels[2] = { "OK", "Cancel" };
    int bw = ui__box_button_w(labels, 2, cw), bh = ch + 8;
    int row_w = 2 * bw + UI_BOX_GAP;

    int lw = LIST_CELLS * cw, lh = LIST_ROWS * ch;
    int pw = SAMPLE_CHARS * maxw, ph = 2 * maxh;           // the label
    int gw = pw + 16, gh = ph + ch + 14;                    // the group around it
    int top = lh > gh ? lh : gh;
    int content_w = lw + UI_BOX_GAP + gw;
    int w = (content_w > row_w ? content_w : row_w) + 2 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + top + UI_BOX_GAP + bh + UI_BOX_MARGIN;

    ui_window *dlg = ui_dialog_new(owner, title, w, h, 0);
    if (dlg == NULL)
        return NULL;
    ui_widget *list = NULL, *label = NULL, *okb = NULL, *cancel = NULL;
    ui_widget *tag = ui_widget_new(dlg, tag_proc, 0, 0, 0, 0, sizeof(ui_widget *));
    bool ok = tag != NULL;
    if (ok) {
        list = ui_list_new(dlg, UI_BOX_MARGIN, UI_BOX_MARGIN, lw, top, 0);
        ok = list != NULL;
    }
    if (ok) {
        *(ui_widget **)ui_widget_data(tag) = list;
        ui_widget *grp = ui_group_new(dlg, UI_BOX_MARGIN + lw + UI_BOX_GAP, UI_BOX_MARGIN,
                                      gw, top, "Preview");
        label = grp != NULL ? ui_label_new(grp, 8, ch + 6, pw, ph, sample) : NULL;
        ok = label != NULL;
    }
    for (int s = 0; ok && s < NFONTS; s++)
        ok = ui_list_add(list, names[s], s) >= 0;
    if (ok) {
        ok = ui_list_select(list, initial, true) == 0 && ui_widget_set_font(label, initial) == 0 &&
             ui_on(list, UI_CHANGED, on_pick, label) == 0;
    }
    if (ok) {
        int by = h - UI_BOX_MARGIN - bh, x = w - UI_BOX_MARGIN - row_w;
        okb = ui__box_button(dlg, "OK", UI_ID_OK, x, by, bw, bh);
        cancel = ui__box_button(dlg, "Cancel", UI_ID_CANCEL, x + bw + UI_BOX_GAP, by, bw, bh);
        ok = okb != NULL && cancel != NULL;
    }
    if (ok) {
        ui_window_set_default(dlg, okb);
        ui_window_set_cancel(dlg, cancel);
        ui_widget_focus(list);
        if (cb != NULL)
            ok = ui_on(dlg, UI_DIALOG_DONE, cb, user) == 0;
    }
    if (!ok) {
        int err = errno;
        ui_widget_destroy(dlg);
        errno = err;
        return NULL;
    }
    return dlg;
}

int ui_font_dialog_font(ui_window *dlg)
{
    if (!ui__alive(dlg, "ui_font_dialog_font"))
        return -1;
    ui_widget *list = dlg->win != NULL ? dialog_list(dlg) : NULL;
    int row = list != NULL ? ui_list_selected(list) : -1;
    if (row < 0)
        return ui__fail("ui_font_dialog_font", EINVAL, "not a font dialog");
    return (int)ui_list_data(list, row);
}

// The blocking form's hook: the pick is copied while the dialog still exists.
static void copy_out(ui_widget *dlg, int event, void *arg, void *user)
{
    (void)event;
    if (*(int *)arg != UI_ID_OK)
        return;
    int font = ui_font_dialog_font(dlg);
    if (font >= 0)
        *(int *)user = font;
}

int ui_font_dialog_run(ui_window *owner, const char *title, int *font)
{
    if (font == NULL)
        return ui__fail("ui_font_dialog_run", EINVAL, "font is NULL");
    ui_window *dlg = ui_font_dialog(owner, title, *font, copy_out, font);
    if (dlg == NULL)
        return -1;
    return ui_dialog_run(dlg);
}
