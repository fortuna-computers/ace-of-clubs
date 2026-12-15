// File dialog (ui.h, task 9.2.21): a modal Open/Save dialog to pick a file.
// Built like the font dialog (ui_fontdlg.c); the folder and path rules are in
// ui_filedir.c. Design: .claude/modules/apps/ui.md, "File dialog (9.2.21)".
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST_ROWS 12
#define CONTENT_CELLS 56

typedef struct {
    ui_window *dlg;
    ui_file_mode mode;
    char dir[UI_FD_PATH_MAX + 1];       // the folder shown
    char onepat[64];                    // a pattern typed in the field: replaces the type's
    ui_fd_filter filt;
    ui_widget *list, *field, *dd, *label;
    int label_cells;
    ui_proc dlg_proc;                   // the dialog's own proc, wrapped for Backspace
    char result[UI_FD_PATH_MAX + 1];
    bool has_result;
} fd_state;

// The folder the last dialog of this process ended in.
static char last_dir[UI_FD_PATH_MAX + 1];

// The tag: a 0x0 child that never paints; its data is the state. Its own proc,
// so the other boxes' readers say "not my kind".
static int tag_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_DESTROY) {
        fd_state *st = *(fd_state **)ui_widget_data(w);
        if (st != NULL) {
            // Remembered here, not in a UI_DIALOG_DONE hook: that one is the program's.
            if (st->has_result)
                ui__fd_parent(st->result, last_dir);
            else
                snprintf(last_dir, sizeof last_dir, "%s", st->dir);
            ui__fd_filter_free(&st->filt);
            free(st);
        }
    }
    return ui_default_proc(w, msg, arg);
}

static fd_state *state_of(ui_window *dlg)
{
    ui_widget *t = dlg->first;
    return t != NULL && t->proc == tag_proc ? *(fd_state **)ui_widget_data(t) : NULL;
}

static void errbox(fd_state *st, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void errbox(fd_state *st, const char *fmt, ...)
{
    char text[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_message_box_run(st->dlg, "Error", text, UI_MB_ERROR);
}

// The patterns in force: a typed one, else the chosen type's, else all files.
static const char *patterns(fd_state *st)
{
    if (st->onepat[0] != '\0')
        return st->onepat;
    if (st->filt.n > 0) {
        int i = ui_list_selected(st->dd);
        return st->filt.pats[i >= 0 ? i : 0];
    }
    return NULL;
}

// The folder's path on the label, cut on the left when it doesn't fit.
static void show_dir(fd_state *st)
{
    const char *s = st->dir;
    char buf[UI_FD_PATH_MAX + 4];
    size_t len = strlen(s);
    if (len > (size_t)st->label_cells && st->label_cells > 3) {
        const char *tail = s + len - (st->label_cells - 3);
        while ((*tail & 0xC0) == 0x80)   // not in the middle of a character
            tail++;
        snprintf(buf, sizeof buf, "...%s", tail);
        s = buf;
    }
    ui_widget_set_text(st->label, s);
}

// The list rows' data: a file, a folder, and the "../" row (the parent folder).
enum { ROW_FILE = 0, ROW_FOLDER = 1, ROW_PARENT = 2 };

// Make dir the folder shown. -1 and errno (nothing changes) when it can't be read.
static int load(fd_state *st, const char *dir)
{
    ui_fd_entry *e = NULL;
    int n = ui__fd_read(dir, patterns(st), st->mode == UI_FILE_FOLDER, &e);
    if (n < 0)
        return -1;
    if (dir != st->dir)   // reloading the folder shown: snprintf must not overlap
        snprintf(st->dir, sizeof st->dir, "%s", dir);
    ui_list_clear(st->list);
    char parent[UI_FD_PATH_MAX + 1];
    ui__fd_parent(dir, parent);
    if (strcmp(parent, dir) != 0)
        ui_list_add(st->list, "../", ROW_PARENT);   // the same as the Up button
    for (int i = 0; i < n; i++) {
        char text[300];
        snprintf(text, sizeof text, e[i].dir ? "%s/" : "%s", e[i].name);
        ui_list_add(st->list, text, e[i].dir ? ROW_FOLDER : ROW_FILE);   // a name that isn't UTF-8 is skipped
    }
    ui__fd_free(e, n);
    show_dir(st);
    return 0;
}

// load(), telling the user when it fails.
static int enter(fd_state *st, const char *dir)
{
    st->onepat[0] = '\0';
    if (load(st, dir) == 0)
        return 0;
    errbox(st, "%s: %s", dir, strerror(errno));
    return -1;
}

static void go_up(fd_state *st)
{
    char parent[UI_FD_PATH_MAX + 1];
    ui__fd_parent(st->dir, parent);
    if (strcmp(parent, st->dir) != 0)
        enter(st, parent);
}

static bool is_dir(const char *path)
{
    struct stat sb;
    return stat(path, &sb) == 0 && S_ISDIR(sb.st_mode);
}

static void finish(fd_state *st, const char *path)
{
    snprintf(st->result, sizeof st->result, "%s", path);
    st->has_result = true;
    ui_dialog_end(st->dlg, UI_ID_OK);
}

// Folder mode: typed text names the folder, else the selected row, else the one shown.
static void accept_folder(fd_state *st)
{
    const char *text = ui_widget_text(st->field);
    char path[UI_FD_PATH_MAX + 1];
    if (text != NULL && text[0] != '\0') {
        if (ui__fd_join(st->dir, text, path, sizeof path) != 0) {
            errbox(st, "The path is too long.");
            return;
        }
        if (!is_dir(path)) {
            errbox(st, "Folder not found: %s", path);
            return;
        }
    } else {
        int row = ui_list_selected(st->list);
        if (row >= 0 && ui_list_data(st->list, row) == ROW_PARENT) {
            ui__fd_parent(st->dir, path);
        } else if (row >= 0) {
            char name[300];
            snprintf(name, sizeof name, "%s", ui_list_text(st->list, row));
            name[strlen(name) - 1] = '\0';   // the "/"
            if (ui__fd_join(st->dir, name, path, sizeof path) != 0) {
                errbox(st, "The path is too long.");
                return;
            }
        } else {
            snprintf(path, sizeof path, "%s", st->dir);
        }
    }
    finish(st, path);
}

static void accept(fd_state *st)
{
    const char *text = ui_widget_text(st->field);
    if (text == NULL || text[0] == '\0') {
        int row = ui_list_selected(st->list);
        if (row >= 0 && ui_list_data(st->list, row) == ROW_PARENT) {
            go_up(st);
        } else if (row >= 0 && ui_list_data(st->list, row) == ROW_FOLDER) {
            char name[300], path[UI_FD_PATH_MAX + 1];
            snprintf(name, sizeof name, "%s", ui_list_text(st->list, row));
            name[strlen(name) - 1] = '\0';   // the "/"
            if (ui__fd_join(st->dir, name, path, sizeof path) == 0)
                enter(st, path);
        }
        return;
    }
    if (strpbrk(text, "*?") != NULL) {   // a pattern: filters the list (as Windows does)
        snprintf(st->onepat, sizeof st->onepat, "%s", text);
        load(st, st->dir);
        return;
    }
    char path[UI_FD_PATH_MAX + 1];
    if (ui__fd_join(st->dir, text, path, sizeof path) != 0) {
        errbox(st, "The path is too long.");
        return;
    }
    if (is_dir(path)) {
        if (enter(st, path) == 0)
            ui_widget_set_text(st->field, "");
        return;
    }
    if (st->mode == UI_FILE_OPEN) {
        if (access(path, F_OK) != 0) {
            errbox(st, "%s: file not found.", text);
            return;
        }
    } else {
        char folder[UI_FD_PATH_MAX + 1];
        ui__fd_parent(path, folder);
        if (ui__fd_readonly(folder)) {
            errbox(st, "%s is read-only.", folder);
            return;
        }
        if (!is_dir(folder)) {
            errbox(st, "%s: no such folder.", folder);
            return;
        }
        if (access(path, F_OK) == 0) {
            char ask[400];
            snprintf(ask, sizeof ask, "%s already exists.\nReplace it?", text);
            if (ui_message_box_run(st->dlg, "Save As", ask, UI_MB_YES_NO | UI_MB_WARNING |
                                   UI_MB_DEFAULT2) != UI_ID_YES)
                return;
        }
    }
    finish(st, path);
}

// ---- Events -----------------------------------------------------------------

static void on_pick(ui_widget *list, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    fd_state *st = user;
    int row = ui_list_selected(list);
    if (row >= 0 && ui_list_data(list, row) == 0)
        ui_widget_set_text(st->field, ui_list_text(list, row));
}

static void on_row_activate(ui_widget *list, int event, void *arg, void *user)
{
    (void)event, (void)arg;
    fd_state *st = user;
    int row = ui_list_selected(list);
    if (row < 0)
        return;
    if (ui_list_data(list, row) == 0)
        ui_widget_set_text(st->field, ui_list_text(list, row));
    else
        ui_widget_set_text(st->field, "");   // accept() enters the selected folder
    accept(st);
}

static void on_field_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    fd_state *st = user;
    if (st->mode == UI_FILE_FOLDER)
        accept_folder(st);
    else
        accept(st);
}

static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    on_field_activate(w, event, arg, user);
}

static void on_up(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    go_up(user);
}

static void on_type(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg;
    fd_state *st = user;
    st->onepat[0] = '\0';
    load(st, st->dir);
}

// Backspace that no widget took (the field edits with it; the list and the
// buttons don't) goes up, wherever the focus is.
static int dialog_proc(ui_widget *dlg, int msg, void *arg)
{
    fd_state *st = state_of(dlg);
    if (st != NULL && msg == UI_MSG_KEY_DOWN) {
        ui_key *k = arg;
        if (k->hid == HID_BACKSPACE && k->mods == 0) {
            go_up(st);
            return 1;
        }
    }
    return st != NULL ? st->dlg_proc(dlg, msg, arg) : ui_default_proc(dlg, msg, arg);
}

// ---- Building ---------------------------------------------------------------

// Where to start: path (a folder, or a file: its folder and its name in the
// field), else the last folder, else the cwd; the first that can be read.
static int start(fd_state *st, const char *path)
{
    char cwd[UI_FD_PATH_MAX + 1] = "/";
    if (getcwd(cwd, sizeof cwd) == NULL)
        strcpy(cwd, "/");
    char first[UI_FD_PATH_MAX + 1] = "";
    if (path != NULL && path[0] != '\0') {
        char full[UI_FD_PATH_MAX + 1];
        if (ui__fd_join(cwd, path, full, sizeof full) == 0) {
            if (is_dir(full)) {
                strcpy(first, full);
            } else {
                ui__fd_parent(full, first);
                if (st->mode != UI_FILE_FOLDER && strcmp(full, "/") != 0)
                    ui_widget_set_text(st->field, strrchr(full, '/') + 1);
            }
        }
    } else if (last_dir[0] != '\0') {
        strcpy(first, last_dir);
    }
    const char *tries[] = { first, cwd, "/" };
    for (int i = 0; i < 3; i++) {
        if (tries[i][0] != '\0' && load(st, tries[i]) == 0)
            return 0;
    }
    return -1;
}

ui_window *ui_file_dialog(ui_window *owner, ui_file_mode mode, const char *title,
                          const char *path, const char *filter, ui_cb cb, void *user)
{
    const char *fn = "ui_file_dialog";
    if (mode != UI_FILE_OPEN && mode != UI_FILE_SAVE && mode != UI_FILE_FOLDER) {
        ui__fail(fn, EINVAL, "mode %d", (int)mode);
        return NULL;
    }
    if (mode == UI_FILE_FOLDER && filter != NULL) {
        ui__fail(fn, EINVAL, "a filter in folder mode");
        return NULL;
    }
    fd_state *st = calloc(1, sizeof *st);
    if (st == NULL) {
        ui__fail(fn, ENOMEM, "out of memory");
        return NULL;
    }
    st->mode = mode;
    if (ui__fd_filter_parse(filter, &st->filt) != 0) {
        int err = errno;
        free(st);
        ui__fail(fn, err, "malformed filter \"%s\"", filter);
        return NULL;
    }
    if (title == NULL)
        title = mode == UI_FILE_OPEN ? "Open" : mode == UI_FILE_SAVE ? "Save As" : "Select Folder";

    int cw = 7, ch = 14;   // the dialog's own font: 0
    ui__font_cell(0, &cw, &ch);
    const char *okname = mode == UI_FILE_OPEN ? "Open" : mode == UI_FILE_SAVE ? "Save" : "Select";
    const char *labels[2] = { okname, "Cancel" };
    int bw = ui__box_button_w(labels, 2, cw), bh = ch + 8, fh = ch + 6;
    int cwid = CONTENT_CELLS * cw;
    int labw = 14 * cw + UI_BOX_GAP;
    int lh = LIST_ROWS * ch;
    int y_list = UI_BOX_MARGIN + bh + UI_BOX_GAP;
    int y_field = y_list + lh + UI_BOX_GAP;
    int y_type = y_field + fh + UI_BOX_GAP;
    int y_btn = (st->filt.n > 0 ? y_type + fh : y_field + fh) + UI_BOX_GAP + 2;
    int w = cwid + 2 * UI_BOX_MARGIN, h = y_btn + bh + UI_BOX_MARGIN;
    st->label_cells = (cwid - bw - UI_BOX_GAP) / cw;

    ui_window *dlg = ui_dialog_new(owner, title, w, h, 0);
    if (dlg == NULL) {
        int err = errno;
        ui__fd_filter_free(&st->filt);
        free(st);
        errno = err;
        return NULL;
    }
    st->dlg = dlg;
    ui_widget *okb = NULL, *cancel = NULL, *upb = NULL;
    ui_widget *tag = ui_widget_new(dlg, tag_proc, 0, 0, 0, 0, sizeof(fd_state *));
    bool ok = tag != NULL;
    if (ok) {
        *(fd_state **)ui_widget_data(tag) = st;   // from here the tag owns st
        st->label = ui_label_new(dlg, UI_BOX_MARGIN, UI_BOX_MARGIN + (bh - ch) / 2,
                                 cwid - bw - UI_BOX_GAP, ch, "");
        upb = ui_button_new(dlg, UI_BOX_MARGIN + cwid - bw, UI_BOX_MARGIN, bw, bh, "Up");
        st->list = ui_list_new(dlg, UI_BOX_MARGIN, y_list, cwid, lh, 0);
        ok = st->label != NULL && upb != NULL && st->list != NULL;
    }
    if (ok) {
        ok = ui_label_new(dlg, UI_BOX_MARGIN, y_field + (fh - ch) / 2, labw, ch, mode == UI_FILE_FOLDER ? "Folder:" : "File name:") != NULL;
        st->field = ok ? ui_field_new(dlg, UI_BOX_MARGIN + labw, y_field, cwid - labw, fh) : NULL;
        ok = st->field != NULL;
    }
    if (ok && st->filt.n > 0) {
        ok = ui_label_new(dlg, UI_BOX_MARGIN, y_type + (fh - ch) / 2, labw, ch, "Files of type:") != NULL;
        st->dd = ok ? ui_dropdown_new(dlg, UI_BOX_MARGIN + labw, y_type, cwid - labw, fh) : NULL;
        ok = st->dd != NULL;
        for (int i = 0; ok && i < st->filt.n; i++) {
            char text[160];
            snprintf(text, sizeof text, "%s (%s)", st->filt.label[i], st->filt.pats[i]);
            ok = ui_list_add(st->dd, text, i) >= 0;
        }
        ok = ok && ui_list_select(st->dd, 0, true) == 0 && ui_on(st->dd, UI_CHANGED, on_type, st) == 0;
    }
    if (ok) {
        int x = w - UI_BOX_MARGIN - 2 * bw - UI_BOX_GAP;
        okb = ui_button_new(dlg, x, y_btn, bw, bh, okname);
        cancel = ui__box_button(dlg, "Cancel", UI_ID_CANCEL, x + bw + UI_BOX_GAP, y_btn, bw, bh);
        ok = okb != NULL && cancel != NULL;
    }
    if (ok) {
        ok = ui_on(okb, UI_CLICKED, on_ok, st) == 0 && ui_on(upb, UI_CLICKED, on_up, st) == 0 &&
             ui_on(st->list, UI_CHANGED, on_pick, st) == 0 &&
             ui_on(st->list, UI_ACTIVATE, on_row_activate, st) == 0 &&
             ui_on(st->field, UI_ACTIVATE, on_field_activate, st) == 0;
    }
    if (ok) {
        st->dlg_proc = dlg->proc;
        dlg->proc = dialog_proc;
        ui_window_set_default(dlg, okb);
        ui_window_set_cancel(dlg, cancel);
        ui_widget_focus(st->list);
        ok = start(st, path) == 0;
        if (ok && cb != NULL)
            ok = ui_on(dlg, UI_DIALOG_DONE, cb, user) == 0;
    }
    if (!ok) {
        int err = errno;
        if (tag == NULL) {
            ui__fd_filter_free(&st->filt);
            free(st);
        }
        ui_widget_destroy(dlg);
        errno = err;
        return NULL;
    }
    return dlg;
}

const char *ui_file_dialog_path(ui_window *dlg)
{
    if (!ui__alive(dlg, "ui_file_dialog_path"))
        return NULL;
    fd_state *st = dlg->win != NULL ? state_of(dlg) : NULL;
    if (st == NULL) {
        ui__fail("ui_file_dialog_path", EINVAL, "not a file dialog");
        return NULL;
    }
    return st->has_result ? st->result : NULL;
}

// The blocking form's hook: the path is copied while the dialog still exists.
typedef struct {
    char *buf;
    size_t size;
    bool too_long;
} run_dest;

static void copy_out(ui_widget *dlg, int event, void *arg, void *user)
{
    (void)event;
    run_dest *d = user;
    if (*(int *)arg != UI_ID_OK)
        return;
    const char *p = ui_file_dialog_path(dlg);
    if (p == NULL)
        return;
    if (strlen(p) >= d->size)
        d->too_long = true;
    else
        memcpy(d->buf, p, strlen(p) + 1);
}

int ui_file_dialog_run(ui_window *owner, ui_file_mode mode, const char *title,
                       const char *filter, char *path, size_t size)
{
    const char *fn = "ui_file_dialog_run";
    if (path == NULL || size == 0)
        return ui__fail(fn, EINVAL, "path NULL or size 0");
    if (memchr(path, '\0', size) == NULL)
        return ui__fail(fn, EINVAL, "path not NUL-ended within %zu bytes", size);
    run_dest dest = { path, size, false };
    ui_window *dlg = ui_file_dialog(owner, mode, title, path, filter, copy_out, &dest);
    if (dlg == NULL)
        return -1;
    int r = ui_dialog_run(dlg);
    if (dest.too_long)
        return ui__fail(fn, ENAMETOOLONG, "the picked path doesn't fit in %zu bytes", size);
    return r;
}
