// Font dialog (ui.h, tasks 9.2.20, 18.5.2c): a list of font names (the built-in fonts and the
// .fvf files), a preview of sample text in the selected one, Browse..., OK and Cancel. Built like the
// input box (ui_inputbox.c) and sharing its helpers.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_font.h"

#define MAX_NAMES 48   // the list: 5 built in, the folders' files, a Browse pick, the initial name
#define LIST_CELLS 22
#define LIST_ROWS 6
#define PREVIEW_CELL_W 10   // the preview is sized for at least Terminus 10x20
#define PREVIEW_CELL_H 20
#define FONT_FILTER "Font files|*.fvf|All files|*"

static const char sample[] = "The quick brown fox\njumps over the lazy dog\n0123456789 ({[<>]}) !?";
#define SAMPLE_CHARS 22   // the longest line of the sample
#define SAMPLE_LINES 3

// The tag: a 0x0 child that never paints; its data is the dialog's state. Its own proc
// (not the boxes' tag) so the other boxes' readers say "not my kind". The names live here:
// a list row's data is an index into names[].
struct state {
    ui_widget *list, *label;
    int n;
    char names[MAX_NAMES][UI_FONT_NAME_MAX];
};

static int tag_proc(ui_widget *w, int msg, void *arg)
{
    return ui_default_proc(w, msg, arg);
}

static struct state *dialog_state(ui_window *dlg)
{
    ui_widget *t = dlg->first;
    return t != NULL && t->proc == tag_proc ? ui_widget_data(t) : NULL;
}

// A name the dialog can hold: "0".."4" or an absolute path.
static bool valid_name(const char *name)
{
    if (name == NULL)
        return false;
    return (name[0] >= '0' && name[0] <= '4' && name[1] == '\0') ||
           (name[0] == '/' && strlen(name) < UI_FONT_NAME_MAX);
}

// The preview label shows the row's font; a file that does not load previews in font 0
// (ui_font_load logs why).
static void show_preview(struct state *st, int row)
{
    int slot = ui_font_load(st->names[row]);
    ui_widget_set_font(st->label, slot >= 0 ? slot : 0);
    ui_widget_invalidate(st->label);
}

// The label's address is not enough here: the list's user is the state.
static void on_pick(ui_widget *list, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    int row = ui_list_selected(list);
    if (row >= 0)
        show_preview(user, (int)ui_list_data(list, row));
}

// Adds a row for name at the end (or returns the row of an equal name); -1 when the list is full.
static int add_name(struct state *st, const char *name)
{
    for (int i = 0; i < st->n; i++)
        if (strcmp(st->names[i], name) == 0)
            return i;
    if (st->n == MAX_NAMES)
        return -1;
    char text[UI_FONT_NAME_MAX + 16];
    ui_font_display_name(name, text, sizeof text);
    if (ui_list_add(st->list, text, st->n) < 0)
        return -1;
    snprintf(st->names[st->n], UI_FONT_NAME_MAX, "%s", name);
    return st->n++;
}

// Browse...: the file dialog on top of this one; the pick joins the list and is selected.
static void on_browse(ui_widget *btn, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    struct state *st = user;
    char path[UI_FONT_NAME_MAX];
    snprintf(path, sizeof path, "%s", "/sd/fonts");
    if (ui_file_dialog_run(ui__root(btn), UI_FILE_OPEN, "Select Font", FONT_FILTER, path, sizeof path) != UI_ID_OK)
        return;
    int row = add_name(st, path);
    if (row < 0) {
        ui__fail("ui_font_dialog", ENOSPC, "%s: the font list is full", path);
        return;
    }
    ui_list_select(st->list, row, true);
    show_preview(st, row);
}

ui_window *ui_font_dialog(ui_window *owner, const char *title, const char *initial, ui_cb cb, void *user)
{
    const char *fn = "ui_font_dialog";
    if (!valid_name(initial)) {
        ui__fail(fn, EINVAL, "font \"%s\" is neither 0-4 nor an absolute path", initial != NULL ? initial : "(null)");
        return NULL;
    }
    if (title == NULL)
        title = "Font";

    int cw = 7, ch = 14;   // the dialog's own font: 0
    ui__font_cell(0, &cw, &ch);
    int maxw = PREVIEW_CELL_W, maxh = PREVIEW_CELL_H;   // the preview is sized for the larger
    for (int s = 0; s < 5; s++) {
        int w = 0, h = 0;
        if (ui__font_cell(s, &w, &h)) {
            maxw = w > maxw ? w : maxw;
            maxh = h > maxh ? h : maxh;
        }
    }
    static const char *const labels[3] = { "Browse...", "OK", "Cancel" };
    int bw = ui__box_button_w(labels, 3, cw), bh = ch + 8;
    int row_w = 3 * bw + 2 * UI_BOX_GAP;

    int lw = LIST_CELLS * cw, lh = LIST_ROWS * ch;
    int pw = SAMPLE_CHARS * maxw, ph = SAMPLE_LINES * maxh;   // the label
    int gw = pw + 16, gh = ph + ch + 14;                       // the group around it
    int top = lh > gh ? lh : gh;
    int content_w = lw + UI_BOX_GAP + gw;
    int w = (content_w > row_w ? content_w : row_w) + 2 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + top + UI_BOX_GAP + bh + UI_BOX_MARGIN;

    ui_window *dlg = ui_dialog_new(owner, title, w, h, 0);
    if (dlg == NULL)
        return NULL;
    ui_widget *okb = NULL, *cancel = NULL, *browse = NULL;
    ui_widget *tag = ui_widget_new(dlg, tag_proc, 0, 0, 0, 0, sizeof(struct state));
    struct state *st = tag != NULL ? ui_widget_data(tag) : NULL;
    bool ok = st != NULL;
    if (ok) {
        memset(st, 0, sizeof *st);
        st->list = ui_list_new(dlg, UI_BOX_MARGIN, UI_BOX_MARGIN, lw, top, 0);
        ok = st->list != NULL;
    }
    if (ok) {
        ui_widget *grp = ui_group_new(dlg, UI_BOX_MARGIN + lw + UI_BOX_GAP, UI_BOX_MARGIN,
                                      gw, top, "Preview");
        st->label = grp != NULL ? ui_label_new(grp, 8, ch + 6, pw, ph, sample) : NULL;
        ok = st->label != NULL;
    }
    int pick = -1;
    if (ok) {
        // An initial name that is not in the folders (a file elsewhere) is the first row.
        char (*found)[UI_FONT_NAME_MAX] = malloc(sizeof(char[MAX_NAMES][UI_FONT_NAME_MAX]));
        ok = found != NULL;
        if (ok) {
            int nfound = ui_font_list(found, MAX_NAMES - 1);
            bool known = false;
            for (int i = 0; i < nfound; i++)
                known = known || strcmp(found[i], initial) == 0;
            if (!known)
                ok = add_name(st, initial) >= 0;
            for (int i = 0; ok && i < nfound; i++)
                ok = add_name(st, found[i]) >= 0;
            free(found);
        }
        for (int i = 0; ok && i < st->n; i++)
            if (strcmp(st->names[i], initial) == 0)
                pick = i;
        ok = ok && pick >= 0;
    }
    if (ok) {
        ok = ui_list_select(st->list, pick, true) == 0 && ui_on(st->list, UI_CHANGED, on_pick, st) == 0;
        if (ok)
            show_preview(st, pick);
    }
    if (ok) {
        int by = h - UI_BOX_MARGIN - bh, x = w - UI_BOX_MARGIN - row_w;
        browse = ui_button_new(dlg, x, by, bw, bh, "Browse...");
        ok = browse != NULL && ui_on(browse, UI_CLICKED, on_browse, st) == 0;
        okb = ui__box_button(dlg, "OK", UI_ID_OK, x + bw + UI_BOX_GAP, by, bw, bh);
        cancel = ui__box_button(dlg, "Cancel", UI_ID_CANCEL, x + 2 * (bw + UI_BOX_GAP), by, bw, bh);
        ok = ok && okb != NULL && cancel != NULL;
    }
    if (ok) {
        ui_window_set_default(dlg, okb);
        ui_window_set_cancel(dlg, cancel);
        ui_widget_focus(st->list);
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

const char *ui_font_dialog_font(ui_window *dlg)
{
    if (!ui__alive(dlg, "ui_font_dialog_font"))
        return NULL;
    struct state *st = dlg->win != NULL ? dialog_state(dlg) : NULL;
    int row = st != NULL ? ui_list_selected(st->list) : -1;
    if (row < 0) {
        ui__fail("ui_font_dialog_font", EINVAL, "not a font dialog");
        return NULL;
    }
    return st->names[(int)ui_list_data(st->list, row)];
}

// The blocking form's hook: the pick is copied while the dialog still exists.
struct out {
    char *font;
    size_t size;
    int err;
};

static void copy_out(ui_widget *dlg, int event, void *arg, void *user)
{
    (void)event;
    struct out *o = user;
    if (*(int *)arg != UI_ID_OK)
        return;
    const char *name = ui_font_dialog_font(dlg);
    if (name == NULL)
        return;
    if (strlen(name) >= o->size)
        o->err = ENAMETOOLONG;
    else
        memcpy(o->font, name, strlen(name) + 1);
}

int ui_font_dialog_run(ui_window *owner, const char *title, char *font, size_t size)
{
    if (font == NULL || size == 0 || memchr(font, '\0', size) == NULL)
        return ui__fail("ui_font_dialog_run", EINVAL, "font is NULL or not NUL-ended");
    struct out o = { font, size, 0 };
    ui_window *dlg = ui_font_dialog(owner, title, font, copy_out, &o);
    if (dlg == NULL)
        return -1;
    int r = ui_dialog_run(dlg);
    if (r == UI_ID_OK && o.err != 0)
        return ui__fail("ui_font_dialog_run", o.err, "the font name does not fit in %zu bytes", size);
    return r;
}
