// Find / Replace dialog (ui.h, task 9.4d2): it searches nothing, it hands the
// app requests (UI_FIND). Built like the font dialog (ui_fontdlg.c), with its
// own tag child holding the dialog's state.
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

typedef struct {
    bool replace;
    ui_widget *what, *with;
    ui_widget *c_case, *c_word, *c_wrap;
    ui_widget *r_up, *r_down;          // find mode only
    ui_widget *b_next, *b_one, *b_all; // b_one and b_all: replace mode only
    ui_find_req last;                  // the last request sent (what[0] == 0: none yet)
} find_state;

static int tag_proc(ui_widget *w, int msg, void *arg)
{
    return ui_default_proc(w, msg, arg);
}

static find_state *state_of(ui_window *dlg)
{
    ui_widget *t = dlg->first;
    return t != NULL && t->proc == tag_proc ? ui_widget_data(t) : NULL;
}

static void copy_text(char *dst, const char *src)
{
    strncpy(dst, src, UI_FIND_TEXT_MAX - 1);   // the fields' limit makes it fit
    dst[UI_FIND_TEXT_MAX - 1] = '\0';
}

static void fill_req(find_state *st, ui_find_action action, ui_find_req *r)
{
    memset(r, 0, sizeof *r);
    r->action = action;
    if (ui_check_get(st->c_case))
        r->flags |= UI_FIND_CASE;
    if (ui_check_get(st->c_word))
        r->flags |= UI_FIND_WORD;
    if (ui_check_get(st->c_wrap))
        r->flags |= UI_FIND_WRAP;
    if (st->r_up != NULL && ui_radio_get(st->r_up))
        r->flags |= UI_FIND_UP;
    copy_text(r->what, ui_widget_text(st->what));
    if (st->replace)
        copy_text(r->with, ui_widget_text(st->with));
}

static void on_button(ui_widget *b, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    ui_window *dlg = ui__root(b);
    find_state *st = state_of(dlg);
    if (st == NULL || ui_widget_text(st->what)[0] == '\0')
        return;
    ui_find_action action = b == st->b_next  ? UI_FIND_NEXT
                          : b == st->b_one   ? UI_FIND_REPLACE_ONE
                                             : UI_FIND_REPLACE_ALL;
    ui_find_req req;
    fill_req(st, action, &req);
    st->last = req;
    ui_emit(dlg, UI_FIND, &req);
    if (!st->replace)
        ui_dialog_end(dlg, UI_ID_OK);   // -1 if the callback ended it: nothing to do
}

// "Find what" empty: the three buttons are off (and so is Enter).
static void on_what(ui_widget *field, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    find_state *st = state_of(ui__root(field));
    if (st == NULL)
        return;
    bool on = ui_widget_text(st->what)[0] != '\0';
    ui_widget_enable(st->b_next, on);
    if (st->replace) {
        ui_widget_enable(st->b_one, on);
        ui_widget_enable(st->b_all, on);
    }
}

static void on_cancel(ui_widget *b, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    ui_dialog_end(ui__root(b), UI_ID_CANCEL);
}

static ui_widget *button(ui_window *dlg, const char *label, int x, int y, int w, int h,
                         ui_cb cb)
{
    ui_widget *b = ui_button_new(dlg, x, y, w, h, label);
    if (b != NULL && ui_on(b, UI_CLICKED, cb, NULL) != 0)
        return NULL;
    return b;
}

ui_window *ui_find_dialog(ui_window *owner, bool replace, const ui_find_req *init,
                          ui_cb cb, void *user)
{
    const char *fn = "ui_find_dialog";
    if (init != NULL) {
        if (memchr(init->what, '\0', UI_FIND_TEXT_MAX) == NULL ||
            memchr(init->with, '\0', UI_FIND_TEXT_MAX) == NULL) {
            ui__fail(fn, EINVAL, "text not NUL-ended");
            return NULL;
        }
        if (!ui__utf8_valid(init->what) || !ui__utf8_valid(init->with)) {
            ui__fail(fn, EINVAL, "invalid UTF-8 in the initial text");
            return NULL;
        }
        if ((init->flags & ~(unsigned)(UI_FIND_CASE | UI_FIND_WORD | UI_FIND_UP | UI_FIND_WRAP)) != 0) {
            ui__fail(fn, EINVAL, "flags 0x%x", init->flags);
            return NULL;
        }
    }

    int cw = 7, ch = 14;   // the dialog's own font: 0
    ui__font_cell(0, &cw, &ch);
    static const char *const labels[4] = { "Find Next", "Replace", "Replace All", "Cancel" };
    int bw = ui__box_button_w(labels, 4, cw), bh = ch + 8;
    int nbtn = replace ? 4 : 2;

    int fh = ch + 6, row = ch + 6;
    int lab_w = 13 * cw;                       // "Replace with:"
    int fw = 22 * cw;
    int left_w = lab_w + UI_BOX_GAP + fw;
    int gw = 14 * cw, gh = ch + 4 + 2 * row + 4;   // the Direction group
    int opt_h = gh > 3 * row ? gh : 3 * row;
    int fields_h = (replace ? 2 : 1) * fh + (replace ? UI_BOX_GAP : 0);
    int left_h = fields_h + UI_BOX_GAP + opt_h;
    int btn_h = nbtn * bh + (nbtn - 1) * 6;
    int w = UI_BOX_MARGIN + left_w + UI_BOX_GAP + bw + UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN * 2 + (left_h > btn_h ? left_h : btn_h);

    ui_window *dlg = ui_dialog_new(owner, replace ? "Replace" : "Find", w, h, 0);
    if (dlg == NULL)
        return NULL;
    ui_widget *tag = ui_widget_new(dlg, tag_proc, 0, 0, 0, 0, sizeof(find_state));
    bool ok = tag != NULL;
    find_state *st = ok ? ui_widget_data(tag) : NULL;
    if (ok) {
        memset(st, 0, sizeof *st);
        st->replace = replace;
        int x = UI_BOX_MARGIN + lab_w + UI_BOX_GAP, y = UI_BOX_MARGIN;
        ok = ui_label_new(dlg, UI_BOX_MARGIN, y + 3, lab_w, ch, "Find what:") != NULL;
        st->what = ok ? ui_field_new(dlg, x, y, fw, fh) : NULL;
        ok = st->what != NULL;
        if (ok && replace) {
            y += fh + UI_BOX_GAP;
            ok = ui_label_new(dlg, UI_BOX_MARGIN, y + 3, lab_w, ch, "Replace with:") != NULL;
            st->with = ok ? ui_field_new(dlg, x, y, fw, fh) : NULL;
            ok = st->with != NULL;
        }
        y += fh + UI_BOX_GAP;
        int cwid = 12 * cw + 20;
        if (ok) {
            st->c_case = ui_check_new(dlg, UI_BOX_MARGIN, y, cwid, row, "Match case");
            st->c_word = ui_check_new(dlg, UI_BOX_MARGIN, y + row, cwid, row, "Whole word");
            st->c_wrap = ui_check_new(dlg, UI_BOX_MARGIN, y + 2 * row, cwid, row, "Wrap around");
            ok = st->c_case != NULL && st->c_word != NULL && st->c_wrap != NULL;
        }
        if (ok && !replace) {
            ui_widget *g = ui_group_new(dlg, UI_BOX_MARGIN + left_w - gw, y, gw, gh, "Direction");
            st->r_up = g != NULL ? ui_radio_new(g, 8, ch + 4, gw - 16, row, "Up") : NULL;
            st->r_down = g != NULL ? ui_radio_new(g, 8, ch + 4 + row, gw - 16, row, "Down") : NULL;
            ok = st->r_up != NULL && st->r_down != NULL;
        }
    }
    if (ok) {   // buttons, in a column on the right
        int bx = w - UI_BOX_MARGIN - bw, by = UI_BOX_MARGIN;
        st->b_next = button(dlg, "Find Next", bx, by, bw, bh, on_button);
        ok = st->b_next != NULL;
        if (ok && replace) {
            st->b_one = button(dlg, "Replace", bx, by + bh + 6, bw, bh, on_button);
            st->b_all = button(dlg, "Replace All", bx, by + 2 * (bh + 6), bw, bh, on_button);
            ok = st->b_one != NULL && st->b_all != NULL;
        }
        ui_widget *cancel = ok ? button(dlg, "Cancel", bx, by + (nbtn - 1) * (bh + 6), bw, bh,
                                        on_cancel) : NULL;
        ok = cancel != NULL;
        if (ok) {
            ui_window_set_default(dlg, st->b_next);
            ui_window_set_cancel(dlg, cancel);
        }
    }
    if (ok) {   // initial state
        const ui_find_req *r = init;
        static const ui_find_req none;
        if (r == NULL)
            r = &none;
        ok = ui_field_set_max_length(st->what, UI_FIND_TEXT_MAX - 1) == 0 &&
             ui_widget_set_text(st->what, r->what) == 0 &&
             ui_field_select(st->what, 0, strlen(r->what)) == 0;
        if (ok && replace)
            ok = ui_field_set_max_length(st->with, UI_FIND_TEXT_MAX - 1) == 0 &&
                 ui_widget_set_text(st->with, r->with) == 0;
        if (ok) {
            ui_check_set(st->c_case, r->flags & UI_FIND_CASE);
            ui_check_set(st->c_word, r->flags & UI_FIND_WORD);
            ui_check_set(st->c_wrap, r->flags & UI_FIND_WRAP);
            if (!replace)
                ui_radio_set((r->flags & UI_FIND_UP) ? st->r_up : st->r_down);
            ok = ui_on(st->what, UI_CHANGED, on_what, NULL) == 0;
        }
    }
    if (ok) {
        on_what(st->what, UI_CHANGED, NULL, NULL);   // the buttons' initial state
        ui_widget_focus(st->what);
        if (cb != NULL)
            ok = ui_on(dlg, UI_FIND, cb, user) == 0 && ui_on(dlg, UI_DIALOG_DONE, cb, user) == 0;
    }
    if (!ok) {
        int err = errno;
        ui_widget_destroy(dlg);
        errno = err;
        return NULL;
    }
    return dlg;
}

// The blocking form's hook: the last request is copied while the dialog exists.
typedef struct {
    ui_find_req *req;
    ui_cb cb;
    void *user;
} run_dest;

static void copy_out(ui_widget *dlg, int event, void *arg, void *user)
{
    run_dest *d = user;
    if (event == UI_DIALOG_DONE) {
        find_state *st = state_of(dlg);
        if (st != NULL && st->last.what[0] != '\0')
            *d->req = st->last;
    }
    if (d->cb != NULL)
        d->cb(dlg, event, arg, d->user);
}

int ui_find_dialog_run(ui_window *owner, bool replace, ui_find_req *req, ui_cb cb, void *user)
{
    if (req == NULL)
        return ui__fail("ui_find_dialog_run", EINVAL, "req is NULL");
    run_dest dest = { req, cb, user };
    ui_window *dlg = ui_find_dialog(owner, replace, req, copy_out, &dest);
    if (dlg == NULL)
        return -1;
    return ui_dialog_run(dlg);
}
