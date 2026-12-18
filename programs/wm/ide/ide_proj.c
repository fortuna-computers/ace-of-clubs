// ide_proj.c -- projects: open, close, New Project, the recent list and the
// start pane shown when no project is open. A project is a folder (app.root); the tree, the tabs and the menu
// follow app.open.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ace/config.h>
#include <ace/path.h>

#include "ide.h"
#include "ide_util.h"

// ---- Recent list, through [ide] recent1..8 -------------------------------------------

static void fill_start_list(void)
{
    ui_list_clear(app.start_list);
    for (int i = 0; i < app.recent.n; i++)
        ui_list_add(app.start_list, app.recent.path[i], i);
    ui_widget_set_text(app.start_label, app.recent.n > 0 ? "Recent projects" : "No recent projects yet");
}

// The list changed: save it, and refresh what shows it.
static void recent_changed(void)
{
    if (ide_recent_save(&app.recent, &ide_cfg_ops) != 0)
        fprintf(stderr, "ide: can't save the recent projects: %s\n", strerror(errno));
    fill_start_list();
    ide_menu_changed();
}

// ---- Paths ---------------------------------------------------------------------------

// arg as a clean absolute folder ("." and ".." folded, no trailing "/"): -1 and errno when it
// isn't a folder.
int ide_proj_resolve(const char *arg, char *out, size_t size)
{
    char path[IDE_PATH_MAX], cwd[IDE_PATH_MAX];
    if (getcwd(cwd, sizeof cwd) == NULL)
        return -1;
    if (!ace_path_resolve(cwd, arg, path, sizeof path)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    if (!S_ISDIR(st.st_mode)) {
        errno = ENOTDIR;
        return -1;
    }
    if (strlen(path) >= size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(out, path);
    return 0;
}

// ---- Open and close -------------------------------------------------------------------

// The window as a project (true) or the start pane (false).
static void show_state(bool project)
{
    ui_split_show(app.split, 0, project);
    ui_widget_show(app.tabs, project);
    ui_widget_show(app.start_label, !project);
    ui_widget_show(app.start_list, !project);
    ui_widget_show(app.start_new, !project);
    ui_widget_show(app.start_open, !project);
    char title[96];
    if (project)
        snprintf(title, sizeof title, "%s - IDE", app.name);
    else
        snprintf(title, sizeof title, "IDE");
    ui_window_set_title(app.win, title);
    ide_git_check();   // after app.open changed: the Git menu and buttons
    ide_menu_changed();
    ide_refresh();
    ui_widget_focus(project ? app.tree : app.start_list);
}

bool ide_proj_close(void)
{
    if (!app.open)
        return true;
    ide_run_stop_now();
    if (!ide_tab_close_all())
        return false;
    ide_tab_drop_all();
    ide_def_reset();
    ide_tree_close_root();
    app.open = false;
    app.root[0] = app.name[0] = app.play_dir[0] = '\0';
    show_state(false);
    return true;
}

bool ide_proj_open(const char *folder)
{
    char path[IDE_PATH_MAX];
    if (ide_proj_resolve(folder, path, sizeof path) != 0) {
        ide_error("open", folder, errno);
        return false;
    }
    if (!ide_proj_close())
        return false;
    strcpy(app.root, path);
    app.play_dir[0] = '\0';
    const char *s = strrchr(path, '/');
    snprintf(app.name, sizeof app.name, "%s", s != NULL && s[1] != '\0' ? s + 1 : "/");
    if (ide_tree_open_root() != 0) {
        ide_error("read", app.root, errno != 0 ? errno : EIO);
        app.root[0] = app.name[0] = '\0';
        return false;
    }
    app.open = true;
    ide_recent_push(&app.recent, app.root);
    recent_changed();
    show_state(true);
    ui_widget_focus(app.tree);
    return true;
}

void ide_proj_open_recent(int i)
{
    if (i < 0 || i >= app.recent.n)
        return;
    char path[IDE_PATH_MAX], gone[IDE_PATH_MAX + 32];
    snprintf(path, sizeof path, "%s", app.recent.path[i]);   // the list changes under us
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(gone, sizeof gone, "Folder not found: %s", path);
        ui_message_box_run(app.win, "IDE", gone, UI_MB_OK | UI_MB_WARNING);
        ide_recent_remove(&app.recent, path);
        recent_changed();
        return;
    }
    ide_proj_open(path);
}

void ide_proj_pick(void)
{
    char path[IDE_PATH_MAX] = "";
    if (ui_file_dialog_run(app.win, UI_FILE_FOLDER, "Open Project", NULL, path, sizeof path) == UI_ID_OK)
        ide_proj_open(path);
}

// ---- New project ----------------------------------------------------------------------

// Write text to path (new file); false and errno on failure.
static bool write_new(const char *path, const char *text)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL)
        return false;
    bool ok = fputs(text, fp) >= 0;
    int err = errno;
    if (fclose(fp) != 0 && ok) {
        ok = false;
        err = errno;
    }
    errno = err;
    return ok;
}

// The New Project dialog: a name field and a language drop-down (Lua, Teal). The answers are
// read in on_np_ok, before the dialog's widgets go.
static struct {
    ui_window *dlg;
    ui_widget *name, *lang;
    char text[80];
    bool teal;
} np;

static void on_np_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg;
    bool ok = user != NULL;
    if (ok) {
        snprintf(np.text, sizeof np.text, "%s", ui_widget_text(np.name));
        np.teal = ui_list_selected(np.lang) == 1;
    }
    ui_dialog_end(np.dlg, ok ? UI_ID_OK : UI_ID_CANCEL);
}

// Ask the name and language, starting from name and *teal. true on OK (name and *teal set).
static bool ask_project(char *name, size_t size, bool *teal)
{
    np.dlg = ui_dialog_new(app.win, "New Project", 320, 128, 0);
    if (np.dlg == NULL) {
        ide_error("open", "the New Project dialog", errno);
        return false;
    }
    ui_label_new(np.dlg, 8, 12, 100, 16, "Project name:");
    np.name = ui_field_new(np.dlg, 112, 8, 200, 0);
    ui_label_new(np.dlg, 8, 48, 100, 16, "Language:");
    np.lang = ui_dropdown_new(np.dlg, 112, 44, 120, 0);
    ui_widget *ok = ui_button_new(np.dlg, 142, 92, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(np.dlg, 232, 92, 80, 26, "Cancel");
    if (np.name == NULL || np.lang == NULL || ok == NULL || cancel == NULL
        || ui_list_add(np.lang, "Lua", 0) < 0 || ui_list_add(np.lang, "Teal", 1) < 0) {
        int err = errno;
        ui_widget_destroy(np.dlg);
        ide_error("open", "the New Project dialog", err);
        return false;
    }
    ui_field_set_max_length(np.name, size - 1 < sizeof np.text - 1 ? size - 1 : sizeof np.text - 1);
    ui_widget_set_text(np.name, name);
    ui_list_select(np.lang, *teal ? 1 : 0, true);
    ui_on(ok, UI_CLICKED, on_np_button, ok);
    ui_on(cancel, UI_CLICKED, on_np_button, NULL);
    ui_window_set_default(np.dlg, ok);
    ui_window_set_cancel(np.dlg, cancel);
    ui_widget_focus(np.name);
    if (ui_dialog_run(np.dlg) != UI_ID_OK)
        return false;
    snprintf(name, size, "%s", np.text);
    *teal = np.teal;
    return true;
}

// The new project's main file: a hello world naming the project, in Lua or Teal (with one typed
// function, to show the annotations).
static void hello_text(const char *name, bool teal, char *out, size_t size)
{
    char quoted[160], *w = quoted;
    for (const char *c = name; *c != '\0' && w < quoted + sizeof quoted - 3; c++) {
        if (*c == '"' || *c == '\\')
            *w++ = '\\';
        *w++ = *c;
    }
    *w = '\0';
    if (teal)
        snprintf(out, size,
                 "local function greet(who: string): string\n"
                 "   return \"Hello from \" .. who .. \"!\"\n"
                 "end\n"
                 "\n"
                 "print(greet(\"%s\"))\n", quoted);
    else
        snprintf(out, size, "print(\"Hello from %s!\")\n", quoted);
}

void ide_proj_new(void)
{
    if (!ide_proj_close())   // before anything is made: Cancel leaves no folder behind
        return;
    char parent[IDE_PATH_MAX] = "";
    if (ui_file_dialog_run(app.win, UI_FILE_FOLDER, "Where to create the project", NULL, parent,
                           sizeof parent) != UI_ID_OK)
        return;
    char name[80] = "", dir[IDE_PATH_MAX];
    bool teal = false;
    for (;;) {
        if (!ask_project(name, sizeof name, &teal))
            return;
        struct stat st;
        if (!ide_name_ok(name)) {
            ui_message_box_run(app.win, "IDE", "A name can't be empty, \".\", \"..\", hold a \"/\" or be longer than 63 bytes.",
                               UI_MB_OK | UI_MB_ERROR);
        } else if ((size_t)snprintf(dir, sizeof dir, "%s%s%s", parent,
                                    strcmp(parent, "/") == 0 ? "" : "/", name) >= sizeof dir) {
            ide_error("create", name, ENAMETOOLONG);
        } else if (stat(dir, &st) == 0) {
            ide_error("create", dir, EEXIST);
        } else {
            break;
        }
    }
    char main_file[IDE_PATH_MAX + 16];
    snprintf(main_file, sizeof main_file, "%s/%s", dir, teal ? IDE_MAIN_TL : IDE_MAIN);
    char hello[320];
    hello_text(name, teal, hello, sizeof hello);
    int err = 0;
    if (mkdir(dir, 0777) != 0)
        err = errno;
    else if (!write_new(main_file, hello))
        err = errno != 0 ? errno : EIO;
    if (err != 0) {   // nothing half-made stays
        unlink(main_file);
        rmdir(dir);
        ide_error("create", dir, err);
        return;
    }
    if (ide_proj_open(dir))
        ide_tab_open_quiet(main_file);
}

// ---- The start pane -------------------------------------------------------------------

void ide_proj_layout(int w, int h)
{
    int bw = 140, bh = 24;
    int lh = h - 8 - bh - 8 - 28;
    ui_widget_move(app.start_label, 8, 8, w - 16 > 1 ? w - 16 : 1, 16);
    ui_widget_move(app.start_list, 8, 28, w - 16 > 1 ? w - 16 : 1, lh > 32 ? lh : 32);
    ui_widget_move(app.start_new, 8, h - bh - 8, bw, bh);
    ui_widget_move(app.start_open, 8 + bw + 8, h - bh - 8, bw, bh);
}

static void on_start_list(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int row = ui_list_selected(app.start_list);
    if (row >= 0)
        ide_proj_open_recent((int)ui_list_data(app.start_list, row));
}

static void on_start_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    if (w == app.start_new)
        ide_proj_new();
    else
        ide_proj_pick();
}

void ide_proj_init(void)
{
    ide_recent_load(&app.recent, &ide_cfg_ops);
    ui_widget *pane = app.content;
    app.start_label = ui_label_new(pane, 8, 8, 200, 16, "");
    app.start_list = ui_list_new(pane, 8, 28, 200, 100, 0);
    app.start_new = ui_button_new(pane, 8, 140, 140, 24, "New Project...");
    app.start_open = ui_button_new(pane, 156, 140, 140, 24, "Open Project...");
    if (app.start_label == NULL || app.start_list == NULL || app.start_new == NULL || app.start_open == NULL) {
        fprintf(stderr, "ide: can't make the start pane: %s\n", strerror(errno));
        return;
    }
    ui_on(app.start_list, UI_ACTIVATE, on_start_list, NULL);
    ui_on(app.start_new, UI_CLICKED, on_start_button, NULL);
    ui_on(app.start_open, UI_CLICKED, on_start_button, NULL);
    fill_start_list();
}

// The folder argument (already checked by main), else the newest recent project when
// [ide] reopen is 1 and it still exists, else the start pane.
void ide_proj_start(const char *folder)
{
    if (folder != NULL) {
        ide_proj_open(folder);
        return;
    }
    struct stat st;
    if (app.conf.reopen && app.recent.n > 0 && stat(app.recent.path[0], &st) == 0 && S_ISDIR(st.st_mode)) {
        char path[IDE_PATH_MAX];
        snprintf(path, sizeof path, "%s", app.recent.path[0]);
        if (ide_proj_open(path))
            return;
    }
    show_state(false);
}
