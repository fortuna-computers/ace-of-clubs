// files: the file manager (task 9.9c). A tree of folders on the left, the
// current folder's contents on the right, a status bar under both. Open,
// New Folder, Rename and Delete work, and so do Cut, Copy and Paste (an
// internal clipboard) and dragging rows onto folders; every copy, move and
// delete is a job with a progress dialog (files_job.c).
//
//   files [folder]
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wm_client.h>

#include "files_clip.h"
#include "files_icons.h"
#include "files_job.h"
#include "files_open.h"
#include "files_ops.h"
#include "files_path.h"
#include "files_view.h"
#include "ui.h"

#define WIN_W 520
#define WIN_H 320
#define HID_BACKSPACE 0x2A
#define HID_F2 0x3B
#define HID_F5 0x3E
#define HID_DELETE 0x4C

enum {
    M_OPEN = 1, M_NEWDIR, M_RENAME, M_DELETE, M_CLOSE,
    M_CUT, M_COPY, M_PASTE, M_SELALL, M_UP, M_REFRESH,
};

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *status;
    fview v;
    unsigned menu_mask;       // the commands the menu bar shows enabled
    bool menu_sent;
    fclip clip;
    struct {
        bool from_tree;       // the job's target was the tree's selected folder
        bool cut;             // a move of the clipboard: clear it at the end
        fj_kind kind;
        char parent[FP_PATH_MAX];   // the folder its targets were in
        char dest[FP_PATH_MAX];     // the folder they went to ("" for a delete)
    } job;
    struct {                  // the rows being dragged, taken at UI_DRAG_BEGIN
        char **paths;
        int n;
    } drag;
} app;

// ---- Messages ---------------------------------------------------------------------------

static void error_box(const char *fmt, const char *what, int err)
{
    char text[FP_PATH_MAX + 96];
    snprintf(text, sizeof text, fmt, what, strerror(err));
    ui_message_box_run(app.win, "File Manager", text, UI_MB_OK | UI_MB_ERROR);
}

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL && s[1] != '\0' ? s + 1 : path;
}

// ---- What can be done now -----------------------------------------------------------------

static bool tree_focused(void)
{
    return ui_window_focused(app.win) == app.v.tree;
}

// Rename, delete and cut change the item and the folder holding it.
static bool changeable(const char *path)
{
    char parent[FP_PATH_MAX];
    return fp_parent(parent, sizeof parent, path) == 0 && !fp_read_only(parent)
           && !fp_read_only(path);
}

// Bit n set = command n (an M_ id) is enabled, for the commands acting on
// the tree's selection (tree_pane) or on the list's.
static unsigned enabled(bool tree_pane)
{
    int n = 0;
    char first[FP_PATH_MAX] = "";
    if (tree_pane) {
        ui_tree_node *node = ui_tree_selected(app.v.tree);
        if (node != NULL && fv_node_path(&app.v, node, first, sizeof first) == 0)
            n = 1;
    } else {
        int rows = ui_list_count(app.v.list);
        for (int i = 0; i < rows; i++)
            if (ui_list_is_selected(app.v.list, i)) {
                if (n++ == 0)
                    fv_row_path(&app.v, i, first, sizeof first, NULL);
            }
    }
    bool idle = !fjob_busy();
    unsigned m = 1u << M_CLOSE | 1u << M_REFRESH;
    if (!tree_pane && n >= 1)
        m |= 1u << M_OPEN;
    if (!tree_pane && ui_list_count(app.v.list) > 0)
        m |= 1u << M_SELALL;
    if (strcmp(app.v.cwd, "/") != 0)
        m |= 1u << M_UP;
    if (idle && !fp_read_only(app.v.cwd))
        m |= 1u << M_NEWDIR;
    if (idle && n >= 1 && changeable(first))
        m |= 1u << M_DELETE;
    if (idle && n == 1 && changeable(first))
        m |= 1u << M_RENAME;
    if (idle && n >= 1)
        m |= 1u << M_COPY;
    if (idle && n >= 1 && changeable(first))
        m |= 1u << M_CUT;
    if (idle && !fclip_empty(&app.clip) && !fp_read_only(app.v.cwd))
        m |= 1u << M_PASTE;
    return m;
}

#define FLAG(id) ((mask >> (id)) & 1u ? 0 : WM_MENU_DISABLED)

static void send_menu(unsigned mask)
{
    const unsigned CS = WM_MOD_CTRL | WM_MOD_SHIFT;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, FLAG(M_OPEN), M_OPEN, 0, 0, "Open" },
        { 1, FLAG(M_NEWDIR), M_NEWDIR, CS, 'n', "New Folder" },
        { 1, FLAG(M_RENAME), M_RENAME, 0, WM_KEY_HID(HID_F2), "Rename" },
        { 1, FLAG(M_DELETE), M_DELETE, 0, WM_KEY_HID(HID_DELETE), "Delete" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_CLOSE, WM_MOD_CTRL, 'w', "Close" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, FLAG(M_CUT), M_CUT, WM_MOD_CTRL, 'x', "Cut" },
        { 1, FLAG(M_COPY), M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, FLAG(M_PASTE), M_PASTE, WM_MOD_CTRL, 'v', "Paste" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, FLAG(M_SELALL), M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, FLAG(M_UP), M_UP, 0, 0, "Up" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// The status bar and the menu bar follow the selection and the folder.
static void update_ui(void)
{
    char text[FP_PATH_MAX + 32];
    if (fjob_busy())
        snprintf(text, sizeof text, "%s...", fjob_verb());
    else
        fv_status(&app.v, text, sizeof text);
    ui_widget_set_text(app.status, text);
    unsigned mask = enabled(tree_focused());
    if (!app.menu_sent || mask != app.menu_mask) {
        send_menu(mask);
        app.menu_mask = mask;
        app.menu_sent = true;
    }
}

static void set_title(void)
{
    char title[FP_PATH_MAX + 32];
    snprintf(title, sizeof title, "%s - File Manager", app.v.cwd);
    ui_window_set_title(app.win, title);
}

// ---- Navigation -----------------------------------------------------------------------------

// Show a folder in the list and select it in the tree.
static bool go_to(const char *path)
{
    if (fv_show(&app.v, path) < 0) {
        error_box("Can't open %s: %s", path, errno);
        return false;
    }
    ui_tree_node *node = fv_find_node(&app.v, path);
    ui_tree_select(app.v.tree, node);
    if (node != NULL)
        ui_tree_show(app.v.tree, node);
    set_title();
    update_ui();
    return true;
}

static void cmd_up(void)
{
    char parent[FP_PATH_MAX];
    if (strcmp(app.v.cwd, "/") != 0 && fp_parent(parent, sizeof parent, app.v.cwd) == 0)
        go_to(parent);
}

// Read the current folder again; when it is gone, the nearest one that is not.
static void refresh(void)
{
    char dir[FP_PATH_MAX], up[FP_PATH_MAX];
    struct stat st;
    snprintf(dir, sizeof dir, "%s", app.v.cwd);
    while (strcmp(dir, "/") != 0 && (stat(dir, &st) < 0 || !S_ISDIR(st.st_mode))) {
        if (fp_parent(up, sizeof up, dir) < 0)
            break;
        snprintf(dir, sizeof dir, "%s", up);
    }
    fv_refresh_tree(&app.v, dir);
    if (strcmp(dir, app.v.cwd) != 0)
        go_to(dir);
    else if (fv_show(&app.v, dir) == 0)
        update_ui();
}

// ---- Open ------------------------------------------------------------------------------------

static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

static void open_file(const char *path)
{
    unsigned char head[512];
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        error_box("Can't open %s: %s", base_name(path), errno);
        return;
    }
    ssize_t r = read(fd, head, sizeof head);
    close(fd);
    if (r > 0)
        n = (size_t)r;
    struct stat st;
    bool exec = stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
    const char *prog = fo_opener_path(fo_open_with(base_name(path), head, n, exec));
    char *argv[] = { (char *)prog, (char *)path, NULL };
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, prog, NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    if (err != 0) {
        char what[FP_PATH_MAX + 32];
        snprintf(what, sizeof what, "%s: %s", base_name(path), prog);
        error_box("Can't open %s: %s", what, err);
    }
}

static void cmd_open(void)
{
    int n;
    char **t = fv_targets(&app.v, false, &n);
    if (t == NULL)
        return;
    struct stat st;
    if (n == 1 && stat(t[0], &st) == 0 && S_ISDIR(st.st_mode)) {
        char path[FP_PATH_MAX];
        snprintf(path, sizeof path, "%s", t[0]);
        free(t);
        go_to(path);
        return;
    }
    for (int i = 0; i < n; i++)
        if (stat(t[i], &st) == 0 && !S_ISDIR(st.st_mode))
            open_file(t[i]);
    free(t);
}

// ---- New folder and rename ---------------------------------------------------------------------

// Ask for a name; true with a valid one in name.
static bool ask_name(const char *title, const char *prompt, const char *initial, char *name,
                     size_t size)
{
    if (ui_input_box_run(app.win, title, prompt, initial, 0, name, size) != UI_ID_OK)
        return false;
    if (!fp_valid_name(name)) {
        ui_message_box_run(app.win, title, "That name is not valid: it can't be empty, \".\", "
                           "\"..\" or hold a \"/\".", UI_MB_OK | UI_MB_ERROR);
        return false;
    }
    return true;
}

static void cmd_new_folder(void)
{
    char name[FP_NAME_MAX + 1], path[FP_PATH_MAX];
    if (fjob_busy() || fp_read_only(app.v.cwd))
        return;
    if (!ask_name("New Folder", "Name of the new folder:", "New Folder", name, sizeof name))
        return;
    if (fp_join(path, sizeof path, app.v.cwd, name) < 0 || mkdir(path, 0777) < 0) {
        error_box("Can't create %s: %s", name, errno);
        return;
    }
    refresh();
    fv_select_name(&app.v, name);
    update_ui();
}

static void cmd_rename(bool tree_pane)
{
    int n;
    char **t = fv_targets(&app.v, tree_pane, &n);
    if (t == NULL)
        return;
    char old[FP_PATH_MAX], parent[FP_PATH_MAX], path[FP_PATH_MAX], name[FP_NAME_MAX + 1];
    snprintf(old, sizeof old, "%s", t[0]);
    free(t);
    if (n != 1 || fjob_busy() || !changeable(old) || fp_parent(parent, sizeof parent, old) < 0)
        return;
    if (!ask_name("Rename", "New name:", base_name(old), name, sizeof name)
        || strcmp(name, base_name(old)) == 0)
        return;
    struct stat st;
    if (fp_join(path, sizeof path, parent, name) < 0) {
        error_box("Can't rename to %s: %s", name, errno);
        return;
    }
    // A case-only rename on FAT finds the file itself: let it through.
    if (strcasecmp(name, base_name(old)) != 0 && stat(path, &st) == 0) {
        error_box("Can't rename to %s: %s", name, EEXIST);
        return;
    }
    if (rename(old, path) < 0) {
        error_box("Can't rename %s: %s", base_name(old), errno);
        return;
    }
    fv_refresh_tree(&app.v, parent);
    if (tree_pane) {
        go_to(path);
    } else {
        refresh();
        fv_select_name(&app.v, name);
        update_ui();
    }
}

// ---- Jobs: Delete, Paste and drops --------------------------------------------------------------

static const char *job_noun(fj_kind kind)
{
    return kind == FJ_COPY ? "copy" : kind == FJ_DELETE ? "delete" : "move";
}

// files_job.c calls this when the job ended (and is freed).
static void job_done(fj_state st, int err, const char *path, void *user)
{
    (void)user;
    bool from_tree = app.job.from_tree;
    char parent[FP_PATH_MAX], dest[FP_PATH_MAX];
    snprintf(parent, sizeof parent, "%s", app.job.parent);
    snprintf(dest, sizeof dest, "%s", app.job.dest);
    // What was moved is gone from where it was, even when the job stopped.
    if (app.job.cut)
        fclip_clear(&app.clip);
    fv_refresh_tree(&app.v, parent);
    if (dest[0] != '\0')
        fv_refresh_tree(&app.v, dest);
    if (from_tree && app.job.kind == FJ_DELETE)
        go_to(parent);
    else
        refresh();
    if (st == FJ_FAILED) {
        char fmt[48];
        snprintf(fmt, sizeof fmt, "Can't %s %%s: %%s", job_noun(app.job.kind));
        error_box(fmt, path, err);
    }
}

// Start a job over the n paths in srcs; they all come from one folder.
static bool job_start(fj_kind kind, const char *const *srcs, int n, const char *dest, bool from_tree,
                      bool cut)
{
    if (fjob_start(app.win, kind, srcs, n, dest, job_done, NULL) < 0) {
        error_box("Can't %s: %s", job_noun(kind), errno);
        return false;
    }
    app.job.kind = kind;
    app.job.from_tree = from_tree;
    app.job.cut = cut;
    snprintf(app.job.dest, sizeof app.job.dest, "%s", dest != NULL ? dest : "");
    fp_parent(app.job.parent, sizeof app.job.parent, srcs[0]);
    update_ui();
    return true;
}

static void cmd_delete(bool tree_pane)
{
    int n;
    char **t = fv_targets(&app.v, tree_pane, &n);
    if (t == NULL)
        return;
    if (fjob_busy() || !changeable(t[0])) {
        free(t);
        return;
    }
    char text[FP_PATH_MAX + 32];
    if (n == 1)
        snprintf(text, sizeof text, "Delete '%s'?", base_name(t[0]));
    else
        snprintf(text, sizeof text, "Delete these %d items?", n);
    if (ui_message_box_run(app.win, "Delete", text, UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2)
        != UI_ID_YES) {
        free(t);
        return;
    }
    job_start(FJ_DELETE, (const char *const *)t, n, NULL, tree_pane, false);
    free(t);
}

// Cut and Copy fill the clipboard; nothing is touched until Paste.
static void cmd_clip(bool tree_pane, bool cut)
{
    int n;
    char **t = fv_targets(&app.v, tree_pane, &n);
    if (t == NULL)
        return;
    if (!fjob_busy() && (!cut || changeable(t[0])) && fclip_set(&app.clip, (const char *const *)t, n, cut) < 0)
        error_box("Can't %s: %s", cut ? "cut" : "copy", errno);
    free(t);
    update_ui();
}

static void cmd_paste(void)
{
    if (fjob_busy() || fclip_empty(&app.clip) || fp_read_only(app.v.cwd))
        return;
    char parent[FP_PATH_MAX];
    fj_kind kind = FJ_COPY;
    if (app.clip.cut) {
        // Cut into the folder the items came from changes nothing.
        if (fp_parent(parent, sizeof parent, app.clip.paths[0]) == 0 && strcmp(parent, app.v.cwd) == 0)
            return;
        kind = fp_same_volume(app.clip.paths[0], app.v.cwd) ? FJ_MOVE_RENAME : FJ_MOVE_COPY;
    }
    job_start(kind, (const char *const *)app.clip.paths, app.clip.n, app.v.cwd, false, app.clip.cut);
}

// ---- Drag and drop ----------------------------------------------------------------------------

static void drag_free(void)
{
    free(app.drag.paths);
    app.drag.paths = NULL;
    app.drag.n = 0;
}

// What dropping the dragged rows into dest does, by the Win95 rule: the same
// volume moves, another copies; Ctrl forces a copy, Shift a move. Nothing
// into a read-only folder, the rows' own folder, or a folder inside a row.
static ui_drop_effect drop_effect(const char *dest, unsigned mods)
{
    if (app.drag.n == 0 || fjob_busy() || fp_read_only(dest))
        return UI_DROP_NONE;
    char parent[FP_PATH_MAX];
    for (int i = 0; i < app.drag.n; i++) {
        const char *src = app.drag.paths[i];
        if (fp_parent(parent, sizeof parent, src) < 0 || strcmp(parent, dest) == 0
            || fp_inside(src, dest))
            return UI_DROP_NONE;
    }
    // Moving out of a read-only folder would delete there: only copy.
    if (fp_read_only(parent) || (mods & UI_MOD_CTRL))
        return UI_DROP_COPY;
    if (mods & UI_MOD_SHIFT)
        return UI_DROP_MOVE;
    return fp_same_volume(app.drag.paths[0], dest) ? UI_DROP_MOVE : UI_DROP_COPY;
}

// The folder under the pointer in widget w: a tree node, or a folder row
// that isn't one of the rows being dragged.
static bool drop_target(ui_widget *w, const ui_drag *d, char *dest, size_t size,
                        ui_tree_node **node, int *row)
{
    *node = NULL;
    *row = -1;
    if (w == app.v.tree) {
        *node = ui_tree_node_at(w, d->x, d->y);
        return *node != NULL && fv_node_path(&app.v, *node, dest, size) == 0;
    }
    int r = ui_list_row_at(w, d->x, d->y);
    bool is_dir = false;
    if (r < 0 || ui_list_is_selected(w, r) || fv_row_path(&app.v, r, dest, size, &is_dir) < 0
        || !is_dir)
        return false;
    *row = r;
    return true;
}

static void on_drag_begin(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    ui_drag *d = arg;
    drag_free();
    if (fjob_busy())
        return;
    app.drag.paths = fv_targets(&app.v, false, &app.drag.n);
    d->accept = app.drag.paths != NULL;
}

static void on_drag_over(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_drag *d = arg;
    char dest[FP_PATH_MAX];
    ui_tree_node *node;
    int row;
    d->effect = UI_DROP_NONE;
    if (drop_target(w, d, dest, sizeof dest, &node, &row))
        d->effect = drop_effect(dest, d->mods);
    bool ok = d->effect != UI_DROP_NONE;
    // Outline only the target the drop would go to, in only one pane.
    ui_tree_set_drop_node(app.v.tree, ok && node != NULL ? node : NULL);
    ui_list_set_drop_row(app.v.list, ok && row >= 0 ? row : -1);
}

static void on_drop(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_drag *d = arg;
    char dest[FP_PATH_MAX];
    ui_tree_node *node;
    int row;
    if (!drop_target(w, d, dest, sizeof dest, &node, &row) || d->effect == UI_DROP_NONE)
        return;
    bool copy = d->effect == UI_DROP_COPY;
    fj_kind kind = copy ? FJ_COPY : fp_same_volume(app.drag.paths[0], dest) ? FJ_MOVE_RENAME : FJ_MOVE_COPY;
    job_start(kind, (const char *const *)app.drag.paths, app.drag.n, dest, false, false);
}

static void on_drag_end(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_tree_set_drop_node(app.v.tree, NULL);
    ui_list_set_drop_row(app.v.list, -1);
    drag_free();
}

// ---- Commands -------------------------------------------------------------------------------------

static void run_command(int id, bool tree_pane)
{
    switch (id) {
    case M_OPEN: cmd_open(); break;
    case M_NEWDIR: cmd_new_folder(); break;
    case M_RENAME: cmd_rename(tree_pane); break;
    case M_DELETE: cmd_delete(tree_pane); break;
    case M_CUT: cmd_clip(tree_pane, true); break;
    case M_COPY: cmd_clip(tree_pane, false); break;
    case M_PASTE: cmd_paste(); break;
    case M_CLOSE: ui_widget_destroy(app.win); break;
    case M_SELALL:
        for (int i = 0; i < ui_list_count(app.v.list); i++)
            ui_list_select(app.v.list, i, true);
        update_ui();
        break;
    case M_UP: cmd_up(); break;
    case M_REFRESH: refresh(); break;
    }
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    bool tree_pane = w == app.v.tree || (w == app.win && tree_focused());
    run_command(*(int *)arg, tree_pane);
}

static void on_context(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_context *c = arg;
    bool tree_pane = w == app.v.tree;
    if (tree_pane && !c->keyboard) {
        ui_tree_node *node = ui_tree_node_at(w, c->x, c->y);
        if (node != NULL)
            ui_tree_select(w, node);
    }
    unsigned mask = enabled(tree_pane);
    bool empty_area = !tree_pane && !c->keyboard && ui_list_row_at(w, c->x, c->y) < 0;
    const wm_menu_item row_items[] = {
        { 0, FLAG(M_OPEN), M_OPEN, 0, 0, "Open" },
        { 0, FLAG(M_CUT), M_CUT, 0, 0, "Cut" },
        { 0, FLAG(M_COPY), M_COPY, 0, 0, "Copy" },
        { 0, FLAG(M_PASTE), M_PASTE, 0, 0, "Paste" },
        { 0, FLAG(M_DELETE), M_DELETE, 0, 0, "Delete" },
        { 0, FLAG(M_RENAME), M_RENAME, 0, 0, "Rename" },
        { 0, FLAG(M_NEWDIR), M_NEWDIR, 0, 0, "New Folder" },
    };
    const wm_menu_item empty_items[] = {
        { 0, FLAG(M_PASTE), M_PASTE, 0, 0, "Paste" },
        { 0, FLAG(M_NEWDIR), M_NEWDIR, 0, 0, "New Folder" },
        { 0, 0, M_REFRESH, 0, 0, "Refresh" },
    };
    if (empty_area)
        ui_popup_menu(w, c->x, c->y, empty_items, sizeof empty_items / sizeof empty_items[0]);
    else
        ui_popup_menu(w, c->x, c->y, row_items, sizeof row_items / sizeof row_items[0]);
}

// ---- The widgets' events --------------------------------------------------------------------------------

static void on_expand(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    fv_fill_node(&app.v, arg);
}

static void on_tree_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_tree_node *node = ui_tree_selected(app.v.tree);
    char path[FP_PATH_MAX];
    if (node != NULL && fv_node_path(&app.v, node, path, sizeof path) == 0) {
        if (fv_show(&app.v, path) < 0)
            error_box("Can't open %s: %s", path, errno);
        else
            set_title();
    }
    update_ui();
}

static void on_list_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    update_ui();
}

static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w == app.v.list)
        cmd_open();
}

// Backspace goes up from either pane (the keys the panes leave bubble here).
static int root_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_KEY_DOWN) {
        const ui_key *k = arg;
        if (k->hid == HID_BACKSPACE && k->mods == 0) {
            cmd_up();
            return 1;
        }
    }
    return ui_default_proc(w, msg, arg);
}

static void layout(int w, int h)
{
    int sb = ui_font_height(app.win) + 4, tw = w / 3, ph = h > sb ? h - sb : 1;
    ui_widget_move(app.root, 0, 0, w, h);
    ui_widget_move(app.v.tree, 0, 0, tw, ph);
    ui_widget_move(app.v.list, tw, 0, w - tw, ph);
    ui_widget_move(app.status, 4, ph + 2, w > 8 ? w - 8 : 1, sb - 3);
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    files_icons_upload();
}

// ---- Start ----------------------------------------------------------------------------------------------------

static bool build(void)
{
    files_icons_upload();
    app.win = ui_window_new("File Manager", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, root_proc, 0, 0, WIN_W, WIN_H, 0);
    if (app.root == NULL)
        return false;
    app.v.tree = ui_tree_new(app.root, 0, 0, 1, 1);
    app.v.list = ui_list_new(app.root, 0, 0, 1, 1, UI_LIST_MULTI);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.v.tree == NULL || app.v.list == NULL || app.status == NULL)
        return false;
    ui_tree_set_icon_size(app.v.tree, 16, 16);
    ui_on(app.v.tree, UI_EXPAND, on_expand, NULL);
    ui_on(app.v.tree, UI_CHANGED, on_tree_changed, NULL);
    ui_on(app.v.tree, UI_CONTEXT, on_context, NULL);
    ui_on(app.v.tree, UI_MENU, on_menu, NULL);
    ui_on(app.v.list, UI_CHANGED, on_list_changed, NULL);
    ui_on(app.v.list, UI_ACTIVATE, on_activate, NULL);
    ui_on(app.v.list, UI_CONTEXT, on_context, NULL);
    ui_on(app.v.list, UI_DRAG_BEGIN, on_drag_begin, NULL);
    ui_on(app.v.list, UI_DRAG_OVER, on_drag_over, NULL);
    ui_on(app.v.list, UI_DROP, on_drop, NULL);
    ui_on(app.v.list, UI_DRAG_END, on_drag_end, NULL);
    ui_on(app.v.tree, UI_DRAG_OVER, on_drag_over, NULL);
    ui_on(app.v.tree, UI_DROP, on_drop, NULL);
    ui_on(app.v.list, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    layout(WIN_W, WIN_H);
    return fv_roots(&app.v) == 0;
}

// arg as an absolute path without "." and ".." components or a trailing "/".
static bool absolute_path(const char *arg, char *out, size_t size)
{
    char in[PATH_MAX * 2];
    if (arg[0] == '/') {
        snprintf(in, sizeof in, "%s", arg);
    } else {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof cwd) == NULL)
            return false;
        snprintf(in, sizeof in, "%s/%s", cwd, arg);
    }
    size_t len = 0;
    out[0] = '\0';
    for (const char *p = in; *p != '\0';) {
        size_t n = strcspn(p, "/");
        if (n == 0) {
            p++;
            continue;
        }
        if (n == 1 && p[0] == '.') {
            // nothing
        } else if (n == 2 && p[0] == '.' && p[1] == '.') {
            char *slash = strrchr(out, '/');
            len = slash != NULL ? (size_t)(slash - out) : 0;
            out[len] = '\0';
        } else {
            int w = snprintf(out + len, size - len, "/%.*s", (int)n, p);
            if (w < 0 || (size_t)w >= size - len)
                return false;
            len += (size_t)w;
        }
        p += n;
    }
    if (len == 0)
        snprintf(out, size, "/");
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: files [folder]\n");
        return 2;
    }
    char start[PATH_MAX] = "/sd";
    struct stat st;
    if (argc == 2) {
        if (!absolute_path(argv[1], start, sizeof start) || stat(start, &st) < 0
            || !S_ISDIR(st.st_mode)) {
            fprintf(stderr, "files: %s: not a folder you can open\n", argv[1]);
            return 1;
        }
    } else if (stat(start, &st) < 0) {
        snprintf(start, sizeof start, "/");
    }
    if (strlen(start) >= FP_PATH_MAX) {
        fprintf(stderr, "files: %s: path too long\n", start);
        return 1;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "files: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "files: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_timer(1000, true, reap, NULL);
    ui_widget_focus(app.v.list);
    go_to(start);
    ui_run();
    ui_exit();
    fjob_abort();
    fclip_clear(&app.clip);
    drag_free();
    fv_free(&app.v);
    return 0;
}
