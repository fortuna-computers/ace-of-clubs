// mail_move: see mail_move.h.
#include "mail_move.h"

#include <stdlib.h>

#include "mail_folders.h"

#define DLG_W 300
#define DLG_H 320
#define MAX_DEPTH 16

static struct {
    ui_window *dlg;
    ui_widget *tree, *ok;
    int chosen;
} d;

// The data of a node is index + 1 of a choosable folder, 0 otherwise.
static void on_select(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_tree_node *n = ui_tree_selected(d.tree);
    ui_widget_enable(d.ok, n != NULL && ui_tree_data(d.tree, n) > 0);
}

static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_tree_node *n = ui_tree_selected(d.tree);
    intptr_t v = n != NULL ? ui_tree_data(d.tree, n) : 0;
    if (v <= 0)
        return;
    d.chosen = (int)(v - 1);
    ui_dialog_end(d.dlg, UI_ID_OK);
}

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_CANCEL);
}

int move_pick(ui_window *owner, const imap_folder_t *f, size_t n, int from)
{
    d.chosen = -1;
    d.dlg = ui_dialog_new(owner, "Move to...", DLG_W, DLG_H, 0);
    if (d.dlg == NULL)
        return -1;
    d.tree = ui_tree_new(d.dlg, 8, 8, DLG_W - 16, DLG_H - 56);
    d.ok = ui_button_new(d.dlg, DLG_W - 176, DLG_H - 36, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, DLG_W - 88, DLG_H - 36, 80, 26, "Cancel");
    fnode_t *rows = NULL;
    size_t nrows = 0;
    if (d.tree == NULL || d.ok == NULL || cancel == NULL || folders_tree(f, n, &rows, &nrows) < 0) {
        ui_widget_destroy(d.dlg);
        return -1;
    }
    ui_tree_node *stack[MAX_DEPTH] = { NULL };
    for (size_t i = 0; i < nrows; i++) {
        int depth = rows[i].depth < MAX_DEPTH ? rows[i].depth : MAX_DEPTH - 1;
        ui_tree_node *parent = depth > 0 ? stack[depth - 1] : NULL;
        int k = rows[i].folder;
        bool ok = k >= 0 && k != from && !(f[k].attrs & IMAP_L_NOSELECT);
        stack[depth] = ui_tree_add(d.tree, parent, rows[i].name, ok ? (intptr_t)k + 1 : 0);
        if (parent != NULL)
            ui_tree_expand(d.tree, parent, true);
    }
    free(rows);
    ui_widget_enable(d.ok, false);
    ui_on(d.tree, UI_CHANGED, on_select, NULL);
    ui_on(d.tree, UI_ACTIVATE, on_ok, NULL);
    ui_on(d.ok, UI_CLICKED, on_ok, NULL);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, d.ok);
    ui_window_set_cancel(d.dlg, cancel);
    ui_widget_focus(d.tree);
    ui_dialog_run(d.dlg);
    return d.chosen;
}
