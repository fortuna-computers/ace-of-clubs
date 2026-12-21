// Text theme dialog (ui.h, task 18.7.1c): the list of themes with a live preview, and the
// buttons that edit, copy and delete them. The editor is ui_themeedit.c. Blocking, like the
// font dialog's run form: the state lives in a heap block for the length of the run.
#include "ui_internal.h"
#include "view_themedlg.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_view.h"

#define MAX_THEMES 48
#define LIST_CELLS 24
#define PREVIEW_CELLS 44
#define PREVIEW_LINES 14

static const char sample[] =
    "# A heading\n\n"
    "A paragraph with **bold**, *italic*, `code`, a [link](#) and an [inactive link](-).\n\n"
    "---\n\n"
    "- [x] Done\n- [ ] To do\n\n"
    "```\nint main(void) { return 0; }\n```\n";

// The sample's "-" link shows the inactive link color.
static bool sample_link_active(const char *target, void *user)
{
    (void)user;
    return strcmp(target, "-") != 0;
}

ui_widget *ui__theme_preview_new(ui_widget *parent, int x, int y, int w, int h)
{
    ui_widget *v = ui_view_new(parent, x, y, w, h, 0);
    if (v == NULL)
        return NULL;
    if (ui_view_set_link_check(v, sample_link_active, NULL) < 0
        || ui_view_set_markdown(v, sample, sizeof sample - 1) < 0) {
        int err = errno;
        ui_widget_destroy(v);
        errno = err;
        return NULL;
    }
    return v;
}

int ui__theme_int(const char *text, int lo, int hi, int *out)
{
    if (text == NULL)
        return -1;
    while (*text == ' ')
        text++;
    if (*text < '0' || *text > '9')
        return -1;
    long v = 0;
    for (; *text >= '0' && *text <= '9'; text++) {
        v = v * 10 + (*text - '0');
        if (v > hi)
            return -1;
    }
    while (*text == ' ')
        text++;
    if (*text != '\0' || v < lo)
        return -1;
    *out = (int)v;
    return 0;
}

// ---- Save as -----------------------------------------------------------------------

static void say(ui_window *owner, const char *text)
{
    ui_message_box_run(owner, "Theme", text, UI_MB_OK | UI_MB_WARNING);
}

int ui__theme_save_as(ui_window *owner, ui_text_theme *t)
{
    char name[UI_THEME_NAME_MAX] = "";
    if (ui_theme_is_yours(t->name))
        snprintf(name, sizeof name, "%s", t->name);   // a built-in theme's name is not offered
    for (;;) {
        if (ui_input_box_run(owner, "Save theme as", "Name (a-z, 0-9, _ and -):", name, 0, name, sizeof name) != UI_ID_OK)
            return UI_ID_CANCEL;
        if (!ui_theme_name_ok(name)) {
            say(owner, "A theme name has 1 to 31 characters: a-z, 0-9, _ and -.");
            continue;
        }
        if (ui_theme_is_builtin(name) && !ui_theme_is_yours(name)) {
            say(owner, "That is the name of a built-in theme: pick another.");
            continue;
        }
        if (ui_theme_is_yours(name)) {
            char q[96];
            snprintf(q, sizeof q, "Replace your theme \"%s\"?", name);
            int r = ui_message_box_run(owner, "Theme", q, UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2);
            if (r != UI_ID_YES)
                continue;
        }
        break;
    }
    ui_text_theme copy = *t;
    snprintf(copy.name, sizeof copy.name, "%s", name);
    if (ui_theme_save(&copy) < 0) {
        int err = errno;
        char m[96];
        snprintf(m, sizeof m, "Could not save \"%s\": %s", name, strerror(err));
        say(owner, m);
        errno = err;
        return -1;
    }
    *t = copy;
    return UI_ID_OK;
}

// ---- The dialog --------------------------------------------------------------------

struct state {
    ui_window *dlg;
    const char *prog;
    const char *dflt;
    ui_widget *list, *preview, *edit, *save_as, *del;
    ui_text_theme cur;   // the selected theme, loaded
    int n;
    char names[MAX_THEMES][UI_THEME_NAME_MAX];
    int result;
};

static void show_current(struct state *st)
{
    ui_view_set_theme(st->preview, &st->cur);
    ui_widget_invalidate(st->preview);
    ui_widget_enable(st->del, ui_theme_is_yours(st->cur.name));
}

// Loads the selected row's theme into cur; a theme that cannot be loaded stays unselected
// (the message is the store's log line).
static void on_pick(ui_widget *list, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    struct state *st = user;
    int row = ui_list_selected(list);
    ui_text_theme t;
    if (row < 0 || ui_theme_load(st->names[(int)ui_list_data(list, row)], &t) < 0)
        return;
    st->cur = t;
    show_current(st);
}

// Fills the list from the store and selects name (row 0 when it is not there).
static void refill(struct state *st, const char *name)
{
    ui_list_clear(st->list);
    st->n = ui_theme_list(st->names, MAX_THEMES);
    int pick = 0;
    for (int i = 0; i < st->n; i++) {
        char text[UI_THEME_NAME_MAX + 16];
        const char *mark = ui_theme_is_yours(st->names[i])
                               ? (ui_theme_is_builtin(st->names[i]) ? " (yours)" : "")
                               : " (built-in)";
        snprintf(text, sizeof text, "%s%s", st->names[i], mark);
        ui_list_add(st->list, text, i);
        if (strcmp(st->names[i], name) == 0)
            pick = i;
    }
    if (st->n > 0) {
        ui_list_select(st->list, pick, true);
        ui_text_theme t;
        if (ui_theme_load(st->names[pick], &t) == 0)
            st->cur = t;
    }
    show_current(st);
}

static void on_edit(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    ui_text_theme t = st->cur;
    if (ui__theme_edit_run(st->dlg, &t) == UI_ID_OK)
        refill(st, t.name);
}

static void on_save_as(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    ui_text_theme t = st->cur;
    if (ui__theme_save_as(st->dlg, &t) == UI_ID_OK)
        refill(st, t.name);
}

static void on_delete(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    char q[96];
    snprintf(q, sizeof q, "Delete your theme \"%s\"?", st->cur.name);
    if (ui_message_box_run(st->dlg, "Theme", q, UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2) != UI_ID_YES)
        return;
    if (ui_theme_delete(st->cur.name) < 0) {
        char m[96];
        snprintf(m, sizeof m, "Could not delete \"%s\": %s", st->cur.name, strerror(errno));
        say(st->dlg, m);
        return;
    }
    refill(st, st->dflt);   // a built-in theme it shadowed shows again, selected
}

static void on_ok(ui_widget *btn, int event, void *arg, void *user)
{
    (void)btn, (void)event, (void)arg;
    struct state *st = user;
    if (ui_theme_set_for(st->prog, st->cur.name) < 0) {
        char m[96];
        snprintf(m, sizeof m, "Could not store the choice: %s", strerror(errno));
        say(st->dlg, m);
        return;
    }
    ui_dialog_end(st->dlg, UI_ID_OK);
}

static ui_widget *add_button(struct state *st, const char *label, int x, int y, int w, int h, ui_cb cb)
{
    ui_widget *b = ui_button_new(st->dlg, x, y, w, h, label);
    if (b == NULL || ui_on(b, UI_CLICKED, cb, st) < 0)
        return NULL;
    return b;
}

int ui_theme_dialog_run(ui_window *owner, const char *prog, const char *dflt, ui_text_theme *out)
{
    ui_text_theme start;
    if (ui_theme_for(prog, dflt, &start) < 0)
        return -1;
    struct state *st = calloc(1, sizeof *st);
    if (st == NULL)
        return ui__fail("ui_theme_dialog_run", ENOMEM, "no memory for the dialog");
    st->prog = prog;
    st->dflt = dflt;

    int cw = 7, ch = 14;
    ui__font_cell(0, &cw, &ch);
    static const char *const labels[5] = { "Edit...", "Save as...", "Delete", "OK", "Cancel" };
    int bw = ui__box_button_w(labels, 5, cw), bh = ch + 8;
    int row_w = 5 * bw + 4 * UI_BOX_GAP;
    int lw = LIST_CELLS * cw;
    int pw = PREVIEW_CELLS * cw, ph = PREVIEW_LINES * ch;
    int gw = pw + 16, gh = ph + ch + 14;
    int content_w = lw + UI_BOX_GAP + gw;
    int w = (content_w > row_w ? content_w : row_w) + 2 * UI_BOX_MARGIN;
    int h = UI_BOX_MARGIN + gh + UI_BOX_GAP + bh + UI_BOX_MARGIN;

    ui_window *dlg = ui_dialog_new(owner, "Theme", w, h, 0);
    st->result = -1;
    bool ok = dlg != NULL;
    ui_widget *okb = NULL, *cancel = NULL;
    if (ok) {
        st->dlg = dlg;
        st->list = ui_list_new(dlg, UI_BOX_MARGIN, UI_BOX_MARGIN, lw, gh, 0);
        ui_widget *grp = ui_group_new(dlg, UI_BOX_MARGIN + lw + UI_BOX_GAP, UI_BOX_MARGIN, gw, gh, "Preview");
        st->preview = grp != NULL ? ui__theme_preview_new(grp, 8, ch + 6, pw, ph) : NULL;
        ok = st->list != NULL && st->preview != NULL;
    }
    if (ok) {
        int by = h - UI_BOX_MARGIN - bh, x = UI_BOX_MARGIN;
        int step = bw + UI_BOX_GAP;
        st->edit = add_button(st, "Edit...", x, by, bw, bh, on_edit);
        st->save_as = add_button(st, "Save as...", x + step, by, bw, bh, on_save_as);
        st->del = add_button(st, "Delete", x + 2 * step, by, bw, bh, on_delete);
        int rx = w - UI_BOX_MARGIN - 2 * bw - UI_BOX_GAP;
        okb = add_button(st, "OK", rx, by, bw, bh, on_ok);
        cancel = ui__box_button(dlg, "Cancel", UI_ID_CANCEL, rx + step, by, bw, bh);
        ok = st->edit != NULL && st->save_as != NULL && st->del != NULL && okb != NULL && cancel != NULL;
    }
    if (ok) {
        refill(st, start.name);
        ok = ui_on(st->list, UI_CHANGED, on_pick, st) == 0 && st->n > 0;
        if (st->n == 0)
            errno = ENOENT;
    }
    int result = -1;
    if (ok) {
        ui_window_set_default(dlg, okb);
        ui_window_set_cancel(dlg, cancel);
        ui_widget_focus(st->list);
        result = ui_dialog_run(dlg);
        if (result == UI_ID_OK && out != NULL)
            *out = st->cur;
    } else {
        int err = errno;
        if (dlg != NULL)
            ui_widget_destroy(dlg);
        errno = err;
    }
    int err = errno;
    free(st);
    errno = err;
    return result;
}
