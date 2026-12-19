// The Organize Bookmarks dialog (ui_bookmarks.h, task 17.2e1): a list of titles and a column
// of buttons, with the selected row's URL and description under them (17.18a). Every change
// is saved at once; the dialog holds no copy of the list.
#include "ui_bookmarks.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"

#define DLG_W 420
#define LIST_H 256       // the list and the button column
#define TEXT_LINES 3      // under the list: the URL (1 line) and the description (2)
#define DESC_LINES 2

typedef struct {
    ui_window *dlg;
    bm_list *list;
    const char *path;
    ui_widget *rows;
    ui_widget *url_label, *desc_label;
    int cw, text_w;
    ui_widget *open, *edit, *up, *down, *del;
    int picked;
} state;

// What a row shows: the title, or the URL without its password. buf holds the URL form.
static const char *shown(const state *s, int i, char *buf, size_t size)
{
    const char *t = bm_title(s->list, i);
    return t != NULL && *t != '\0' ? t : bm_url_display(bm_url(s->list, i), buf, size);
}

// text cut to fit max_px on one line, with "..." in place of the cut part.
static void fit_line(const char *text, int cw, int max_px, char *out, size_t size)
{
    size_t cells = (size_t)(max_px / cw);
    size_t len = strlen(text);
    if (len <= cells && len < size) {
        snprintf(out, size, "%s", text);
        return;
    }
    size_t keep = cells > 3 ? cells - 3 : 0;
    if (keep > size - 4)
        keep = size - 4;
    while (keep > 0 && ((unsigned char)text[keep] & 0xC0) == 0x80)
        keep--;   // not inside a UTF-8 sequence
    snprintf(out, size, "%.*s...", (int)keep, text);
}

// The description of a row as at most DESC_LINES wrapped lines; when more would be needed the
// last line is cut and ends in "...". out is empty for no description.
static void wrap_desc(const char *d, int cw, int max_px, char *out, size_t size)
{
    out[0] = '\0';
    int lines = 0, widest = 0;
    char *w = d != NULL && *d != '\0' ? ui__box_wrap(d, cw, max_px, &lines, &widest) : NULL;
    if (w == NULL)
        return;
    char *end = w;
    for (int n = 0; n < DESC_LINES && end != NULL; n++) {
        end = strchr(end, '\n');
        if (end != NULL && n < DESC_LINES - 1)
            end++;
    }
    if (lines > DESC_LINES && end != NULL) {   // end: the newline closing the last line to keep
        *end = '\0';
        char *last = strrchr(w, '\n');
        last = last != NULL ? last + 1 : w;
        size_t keep = strlen(last), room = (size_t)(max_px / cw);
        room = room > 3 ? room - 3 : 0;
        if (keep > room)
            keep = room;
        while (keep > 0 && ((unsigned char)last[keep] & 0xC0) == 0x80)
            keep--;
        strcpy(last + keep, "...");
    }
    snprintf(out, size, "%s", w);
    free(w);
}

// The URL and the description of row (-1: none) in the two labels under the list.
static void show_details(state *s, int row)
{
    char url[1024], line[1100], desc[2 * BM_DESC_MAX + 8];
    line[0] = desc[0] = '\0';
    if (row >= 0) {
        fit_line(bm_url_display(bm_url(s->list, row), url, sizeof url), s->cw, s->text_w, line,
                 sizeof line);
        wrap_desc(bm_desc(s->list, row), s->cw, s->text_w, desc, sizeof desc);
    }
    ui_widget_set_text(s->url_label, line);
    ui_widget_set_text(s->desc_label, desc);
}

// Dim what the selection can't use (no row: all but Close; the first row: no Move Up).
static void sync_buttons(state *s)
{
    int row = ui_list_selected(s->rows), n = bm_count(s->list);
    bool any = row >= 0;
    ui_widget_enable(s->open, any);
    ui_widget_enable(s->edit, any);
    ui_widget_enable(s->del, any);
    ui_widget_enable(s->up, any && row > 0);
    ui_widget_enable(s->down, any && row < n - 1);
    show_details(s, row);
}

// Refills the list from the bookmarks and selects row (clamped; -1 none).
static void refill(state *s, int row)
{
    int n = bm_count(s->list);
    ui_list_clear(s->rows);
    for (int i = 0; i < n; i++) {
        char buf[1024];
        ui_list_add(s->rows, shown(s, i, buf, sizeof buf), i);
    }
    if (row >= n)
        row = n - 1;
    if (row >= 0) {
        ui_list_select(s->rows, row, true);
        ui_list_show(s->rows, row);
    }
    sync_buttons(s);
}

static void saved(state *s)
{
    if (bm_save(s->list, s->path) == 0)
        return;
    char msg[600];
    snprintf(msg, sizeof msg, "Could not save %s:\n%s", s->path, strerror(errno));
    ui_message_box_run(s->dlg, "Bookmarks", msg, UI_MB_OK | UI_MB_ERROR);
}

static void on_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    sync_buttons(user);
}

static void do_open(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    state *s = user;
    int row = ui_list_selected(s->rows);
    if (row < 0)
        return;
    s->picked = row;
    ui_dialog_end(s->dlg, UI_ID_OK);
}

// The Edit Bookmark dialog's children, in creation order (the tag first: ui__box_tag_field
// finds the name field there).
enum { EDIT_TAG, EDIT_URL, EDIT_NAME_LABEL, EDIT_NAME, EDIT_DESC_LABEL, EDIT_DESC, EDIT_OK,
       EDIT_CANCEL };

typedef struct {
    char *title, *note;
} edit_dest;

static ui_widget *nth_child(ui_window *box, int n)
{
    ui_widget *c = box->first;
    while (c != NULL && n-- > 0)
        c = c->next;
    return c;
}

// The dialog's end hook: the texts are copied while the fields still exist.
static void edit_done(ui_widget *box, int event, void *arg, void *user)
{
    (void)event;
    edit_dest *d = user;
    if (*(int *)arg != UI_ID_OK)
        return;
    snprintf(d->title, BM_TITLE_MAX + 1, "%s", ui_widget_text(ui__box_tag_field(box)));
    snprintf(d->note, BM_DESC_MAX + 1, "%s", ui_widget_text(nth_child(box, EDIT_DESC)));
}

// Asks for a new title and description of row; true when OK was pressed (the list is then
// changed and the caller refills and saves).
static bool edit_run(state *s, int row)
{
    int cw = s->cw, ch = 14;
    ui__font_cell(0, &cw, &ch);
    int fw = 44 * cw, fh = ch + 6, bh = ch + 8;
    static const char *const labels[2] = { "OK", "Cancel" };
    int bw = ui__box_button_w(labels, 2, cw);
    int w = fw + 2 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + ch + UI_BOX_GAP + 2 * (ch + 2 + fh + UI_BOX_GAP) + bh + UI_BOX_MARGIN;
    ui_window *box = ui_dialog_new(s->dlg, "Edit Bookmark", w, h, 0);
    if (box == NULL)
        return false;
    char url[1024];
    bm_url_display(bm_url(s->list, row), url, sizeof url);
    fit_line(url, cw, fw, url, sizeof url);
    int y = UI_BOX_MARGIN;
    ui_widget *name = NULL, *desc = NULL, *ok_b = NULL, *cancel = NULL;
    bool ok = ui__box_tag_new(box, NULL) != NULL &&
              ui_label_new(box, UI_BOX_MARGIN, y, fw, ch, url) != NULL;
    y += ch + UI_BOX_GAP;
    ok = ok && ui_label_new(box, UI_BOX_MARGIN, y, fw, ch, "Name:") != NULL;
    y += ch + 2;
    name = ok ? ui_field_new(box, UI_BOX_MARGIN, y, fw, fh) : NULL;
    y += fh + UI_BOX_GAP;
    ok = ok && name != NULL && ui_label_new(box, UI_BOX_MARGIN, y, fw, ch, "Description:") != NULL;
    y += ch + 2;
    desc = ok ? ui_field_new(box, UI_BOX_MARGIN, y, fw, fh) : NULL;
    y += fh + UI_BOX_GAP;
    if (ok && desc != NULL) {
        *(ui_widget **)ui_widget_data(box->first) = name;
        ok = ui_field_set_max_length(name, BM_TITLE_MAX) == 0 &&
             ui_field_set_max_length(desc, BM_DESC_MAX) == 0 &&
             ui_widget_set_text(name, bm_title(s->list, row)) == 0 &&
             ui_widget_set_text(desc, bm_desc(s->list, row)) == 0 &&
             ui_field_select(name, 0, strlen(bm_title(s->list, row))) == 0;
        int x = w - UI_BOX_MARGIN - (2 * bw + UI_BOX_GAP);
        ok_b = ui__box_button(box, "OK", UI_ID_OK, x, y, bw, bh);
        cancel = ui__box_button(box, "Cancel", UI_ID_CANCEL, x + bw + UI_BOX_GAP, y, bw, bh);
        ok = ok && ok_b != NULL && cancel != NULL;
    } else {
        ok = false;
    }
    if (!ok) {
        ui_widget_destroy(box);
        return false;
    }
    ui_window_set_default(box, ok_b);
    ui_window_set_cancel(box, cancel);
    ui_widget_focus(name);
    // The texts are read in UI_DIALOG_DONE: the dialog is gone when ui_dialog_run returns.
    char title[BM_TITLE_MAX + 1], note[BM_DESC_MAX + 1];
    edit_dest dest = { title, note };
    if (ui_on(box, UI_DIALOG_DONE, edit_done, &dest) != 0) {
        ui_widget_destroy(box);
        return false;
    }
    if (ui_dialog_run(box) != UI_ID_OK)
        return false;
    return bm_rename(s->list, row, title) == 0 && bm_set_desc(s->list, row, note) == 0;
}

static void do_edit(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    state *s = user;
    int row = ui_list_selected(s->rows);
    if (row < 0 || !edit_run(s, row))
        return;
    refill(s, row);
    saved(s);
}

static void do_move(state *s, int delta)
{
    int row = ui_list_selected(s->rows);
    if (row < 0 || bm_move(s->list, row, delta) != 0)
        return;
    refill(s, row + delta);
    saved(s);
}

static void do_up(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    do_move(user, -1);
}

static void do_down(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    do_move(user, 1);
}

static void do_delete(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    state *s = user;
    int row = ui_list_selected(s->rows);
    if (row < 0)
        return;
    char msg[BM_TITLE_MAX + 40], buf[1024];
    snprintf(msg, sizeof msg, "Delete \"%s\"?", shown(s, row, buf, sizeof buf));
    if (ui_message_box_run(s->dlg, "Delete Bookmark", msg, UI_MB_YES_NO | UI_MB_QUESTION) !=
        UI_ID_YES)
        return;
    if (bm_delete(s->list, row) != 0)
        return;
    refill(s, row);
    saved(s);
}

static ui_widget *button(state *s, const char *label, int x, int y, int w, int h, ui_cb cb)
{
    ui_widget *b = ui_button_new(s->dlg, x, y, w, h, label);
    if (b != NULL && ui_on(b, UI_CLICKED, cb, s) != 0)
        return NULL;
    return b;
}

int ui_bookmarks_run(ui_window *owner, const char *title, bm_list *list, const char *path)
{
    if (list == NULL || path == NULL) {
        errno = EINVAL;
        return -1;
    }
    int cw = 7, ch = 14;
    ui__font_cell(0, &cw, &ch);
    static const char *const labels[] = { "Open", "Edit...", "Move Up", "Move Down", "Delete",
                                          "Close" };
    int bw = ui__box_button_w(labels, 6, cw), bh = ch + 8;
    int bx = DLG_W - UI_BOX_MARGIN - bw;
    int text_h = TEXT_LINES * ch, dlg_h = LIST_H + UI_BOX_GAP + text_h + 2 * UI_BOX_MARGIN;
    int lw = bx - UI_BOX_GAP - UI_BOX_MARGIN, lh = LIST_H;

    state s = { .list = list, .path = path, .picked = -1 };
    s.dlg = ui_dialog_new(owner, title != NULL ? title : "Organize Bookmarks", DLG_W, dlg_h, 0);
    if (s.dlg == NULL)
        return -1;
    s.cw = cw;
    s.text_w = DLG_W - 2 * UI_BOX_MARGIN;
    s.rows = ui_list_new(s.dlg, UI_BOX_MARGIN, UI_BOX_MARGIN, lw, lh, 0);
    int y = UI_BOX_MARGIN, step = bh + UI_BOX_GAP;
    s.open = button(&s, labels[0], bx, y, bw, bh, do_open);
    s.edit = button(&s, labels[1], bx, y + step, bw, bh, do_edit);
    s.up = button(&s, labels[2], bx, y + 2 * step, bw, bh, do_up);
    s.down = button(&s, labels[3], bx, y + 3 * step, bw, bh, do_down);
    s.del = button(&s, labels[4], bx, y + 4 * step, bw, bh, do_delete);
    ui_widget *close = ui__box_button(s.dlg, labels[5], UI_ID_CANCEL, bx,
                                      UI_BOX_MARGIN + LIST_H - bh, bw, bh);
    int ty = UI_BOX_MARGIN + LIST_H + UI_BOX_GAP;
    s.url_label = ui_label_new(s.dlg, UI_BOX_MARGIN, ty, s.text_w, ch, "");
    s.desc_label = ui_label_new(s.dlg, UI_BOX_MARGIN, ty + ch, s.text_w, DESC_LINES * ch, "");
    bool ok = s.rows != NULL && s.url_label && s.desc_label && s.open && s.edit && s.up && s.down && s.del && close != NULL &&
              ui_on(s.rows, UI_CHANGED, on_pick, &s) == 0 &&
              ui_on(s.rows, UI_ACTIVATE, do_open, &s) == 0;
    if (!ok) {
        int err = errno != 0 ? errno : ENOMEM;
        ui_widget_destroy(s.dlg);
        errno = err;
        return -1;
    }
    refill(&s, bm_count(list) > 0 ? 0 : -1);
    ui_window_set_cancel(s.dlg, close);
    ui_widget_focus(s.rows);

    int result = ui_dialog_run(s.dlg);
    if (result < 0)
        return -1;
    return result == UI_ID_OK ? s.picked : -1;
}
