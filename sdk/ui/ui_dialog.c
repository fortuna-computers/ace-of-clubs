// Dialogs (ui.h, task 9.2.12a): windows the WM keeps modal over their
// owner. The WM blocks the owner; this file keeps each dialog's state on
// its window (ui_win: dialog, ended, dlg_owner), ends dialogs
// (UI_DIALOG_DONE, then destroyed), runs the nested loop of
// ui_dialog_run, and aborts the dialogs of a window that goes.
//
// A dialog's window leaves the screen as soon as it ends, not at the reap:
// a dialog ended inside a callback (where the reap waits for the dispatch
// to return) would otherwise keep its owner blocked until then.
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

// A running ui_dialog_run, innermost first. The result is kept here, not
// on the window, which may be freed before the run returns.
typedef struct dlg_run {
    ui_widget *dlg;
    bool ended;
    int result, err;
    struct dlg_run *outer;
} dlg_run;

static dlg_run *runs;

static bool is_dialog(ui_widget *w)
{
    return w->win != NULL && w->win->dialog;
}

// d is a dialog of owner's chain (owner owns it, directly or through its dialogs).
static bool in_chain(ui_widget *owner, ui_widget *d)
{
    for (ui_widget *o = d->win->dlg_owner; o != NULL; o = o->win->dlg_owner) {
        if (o == owner)
            return true;
        if (!is_dialog(o))
            break;
    }
    return false;
}

// The newest live dialog that hasn't ended, in owner's chain (owner NULL: any).
static ui_widget *newest(ui_widget *owner)
{
    ui_widget *pick = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->dying || !is_dialog(r) || r->win->ended)
            continue;
        if (owner != NULL && !in_chain(owner, r))
            continue;
        if (pick == NULL || r->serial > pick->serial)
            pick = r;
    }
    return pick;
}

static void finish(ui_widget *dlg, int result, int err);

static void abort_chain(ui_widget *owner, int err)
{
    for (ui_widget *d; (d = newest(owner)) != NULL;)
        finish(d, -1, err);
}

// End dlg: its own chain first (ECANCELED), its runs told, UI_DIALOG_DONE,
// then destroyed and off the screen.
static void finish(ui_widget *dlg, int result, int err)
{
    dlg->win->ended = true;
    abort_chain(dlg, ECANCELED);
    for (dlg_run *r = runs; r != NULL; r = r->outer) {
        if (r->dlg == dlg && !r->ended)
            *r = (dlg_run){ dlg, true, result, err, r->outer };
    }
    int arg = result;
    if (err != 0)
        errno = err;
    ui_emit(dlg, UI_DIALOG_DONE, &arg);
    if (!dlg->dying)   // its DONE callback may have destroyed it
        ui__destroy_tree(dlg);
    ui__window_close_now(dlg, err != ECONNRESET);
    if (ui_g.depth == 0)
        ui__reap();
}

bool ui__dialog_destroying(ui_widget *root)
{
    if (is_dialog(root) && !root->win->ended) {
        finish(root, UI_ID_CANCEL, 0);
        return true;
    }
    abort_chain(root, ECANCELED);
    return false;
}

void ui__dialogs_abort_all(int err)
{
    abort_chain(NULL, err);
}

ui_window *ui_dialog_new(ui_window *owner, const char *title, int w, int h, unsigned flags)
{
    if (owner != NULL) {
        if (!ui__alive(owner, "ui_dialog_new"))
            return NULL;
        if (owner->win == NULL || owner->win->owner != NULL) {
            ui__fail("ui_dialog_new", EINVAL, "the owner is not a window");
            return NULL;
        }
    }
    ui_window *dlg = ui__window_new("ui_dialog_new", title, w, h, flags,
                                    owner != NULL ? owner->win->id : 0, true);
    if (dlg != NULL) {
        dlg->win->dialog = true;
        dlg->win->dlg_owner = owner;
    }
    return dlg;
}

// dlg is a live dialog that hasn't ended: false after logging.
static bool dialog_ok(ui_window *dlg, const char *fn)
{
    if (!ui__alive(dlg, fn))
        return false;
    if (!is_dialog(dlg)) {
        ui__fail(fn, EINVAL, "not a dialog");
        return false;
    }
    if (dlg->win->ended) {
        ui__fail(fn, EINVAL, "the dialog has ended");
        return false;
    }
    return true;
}

int ui_dialog_end(ui_window *dlg, int result)
{
    if (!dialog_ok(dlg, "ui_dialog_end"))
        return -1;
    if (result < 0)
        return ui__fail("ui_dialog_end", EINVAL, "result %d", result);
    finish(dlg, result, 0);
    return 0;
}

int ui_dialog_run(ui_window *dlg)
{
    if (!ui_g.connected)
        return ui__fail("ui_dialog_run", ENOTCONN, "ui_init has not been called");
    if (!dialog_ok(dlg, "ui_dialog_run"))
        return -1;
    dlg_run run = { .dlg = dlg, .outer = runs };
    runs = &run;
    int err = 0;
    for (;;) {
        if (ui_dispatch() < 0)
            err = errno;
        if (!run.ended && ui_g.quit)
            finish(dlg, -1, ECANCELED);   // not ended: still alive
        if (run.ended || err != 0)
            break;
        if (ui__loop_wait("ui_dialog_run") < 0) {
            err = errno;
            break;
        }
    }
    runs = run.outer;
    if (run.ended && run.result >= 0)
        return run.result;
    errno = run.ended ? run.err : err;
    return -1;
}
