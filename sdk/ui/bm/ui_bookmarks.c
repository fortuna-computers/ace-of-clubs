// The Organize Bookmarks dialog (ui_bookmarks.h, task 17.2e1): a list of titles and a column
// of buttons. Every change is saved at once; the dialog holds no copy of the list.
#include "ui_bookmarks.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ui_internal.h"

#define DLG_W 420
#define DLG_H 280

typedef struct {
    ui_window *dlg;
    bm_list *list;
    const char *path;
    ui_widget *rows;
    ui_widget *open, *rename, *up, *down, *del;
    int picked;
} state;

// What a row shows: the title, or the URL without its password. buf holds the URL form.
static const char *shown(const state *s, int i, char *buf, size_t size)
{
    const char *t = bm_title(s->list, i);
    return t != NULL && *t != '\0' ? t : bm_url_display(bm_url(s->list, i), buf, size);
}

// Dim what the selection can't use (no row: all but Close; the first row: no Move Up).
static void sync_buttons(state *s)
{
    int row = ui_list_selected(s->rows), n = bm_count(s->list);
    bool any = row >= 0;
    ui_widget_enable(s->open, any);
    ui_widget_enable(s->rename, any);
    ui_widget_enable(s->del, any);
    ui_widget_enable(s->up, any && row > 0);
    ui_widget_enable(s->down, any && row < n - 1);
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

static void do_rename(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    state *s = user;
    int row = ui_list_selected(s->rows);
    if (row < 0)
        return;
    char buf[BM_TITLE_MAX + 1];
    snprintf(buf, sizeof buf, "%s", bm_title(s->list, row));
    char url[1024];
    if (ui_input_box_run(s->dlg, "Rename Bookmark", bm_url_display(bm_url(s->list, row), url, sizeof url),
                         buf, 0, buf, sizeof buf) != UI_ID_OK)
        return;
    if (bm_rename(s->list, row, buf) != 0)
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
    static const char *const labels[] = { "Open", "Rename...", "Move Up", "Move Down", "Delete",
                                          "Close" };
    int bw = ui__box_button_w(labels, 6, cw), bh = ch + 8;
    int bx = DLG_W - UI_BOX_MARGIN - bw;
    int lw = bx - UI_BOX_GAP - UI_BOX_MARGIN, lh = DLG_H - 2 * UI_BOX_MARGIN;

    state s = { .list = list, .path = path, .picked = -1 };
    s.dlg = ui_dialog_new(owner, title != NULL ? title : "Organize Bookmarks", DLG_W, DLG_H, 0);
    if (s.dlg == NULL)
        return -1;
    s.rows = ui_list_new(s.dlg, UI_BOX_MARGIN, UI_BOX_MARGIN, lw, lh, 0);
    int y = UI_BOX_MARGIN, step = bh + UI_BOX_GAP;
    s.open = button(&s, labels[0], bx, y, bw, bh, do_open);
    s.rename = button(&s, labels[1], bx, y + step, bw, bh, do_rename);
    s.up = button(&s, labels[2], bx, y + 2 * step, bw, bh, do_up);
    s.down = button(&s, labels[3], bx, y + 3 * step, bw, bh, do_down);
    s.del = button(&s, labels[4], bx, y + 4 * step, bw, bh, do_delete);
    ui_widget *close = ui__box_button(s.dlg, labels[5], UI_ID_CANCEL, bx, DLG_H - UI_BOX_MARGIN - bh,
                                      bw, bh);
    bool ok = s.rows != NULL && s.open && s.rename && s.up && s.down && s.del && close != NULL &&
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
