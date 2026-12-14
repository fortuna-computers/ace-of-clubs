// ide_proj.c -- projects: open, close, New Project, the recent list, the
// .project file's load and save, and the start pane shown when no project is
// open. A project is a folder (app.root); the tree, the tabs and the menu
// follow app.open.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ace/config.h>

#include "ide.h"
#include "ide_util.h"

#define PROJECT_MAX 65536   // bytes of .project read; more is refused

// ---- Recent list, through [ide] recent1..8 -------------------------------------------

static int cfg_get(const char *key, char *buf, size_t n, void *user)
{
    (void)user;
    if (!ace_config_has("ide", key))
        return -1;
    return ace_config_get("ide", key, "", buf, n) == 0 ? 0 : -1;
}

static int cfg_set(const char *key, const char *value, void *user)
{
    (void)user;
    return value != NULL ? ace_config_set("ide", key, value) : (ace_config_unset("ide", key) < 0 ? -1 : 0);
}

static const ide_recent_ops cfg_ops = { cfg_get, cfg_set, NULL };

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
    if (ide_recent_save(&app.recent, &cfg_ops) != 0)
        fprintf(stderr, "ide: can't save the recent projects: %s\n", strerror(errno));
    fill_start_list();
    ide_menu_changed();
}

// ---- Paths ---------------------------------------------------------------------------

// arg as an absolute folder without a trailing "/" or "/.": -1 and errno when it isn't a folder.
int ide_proj_resolve(const char *arg, char *out, size_t size)
{
    char path[IDE_PATH_MAX];
    size_t n;
    if (arg[0] == '/') {
        n = (size_t)snprintf(path, sizeof path, "%s", arg);
    } else {
        char cwd[IDE_PATH_MAX];
        if (getcwd(cwd, sizeof cwd) == NULL)
            return -1;
        n = (size_t)snprintf(path, sizeof path, "%s/%s", strcmp(cwd, "/") == 0 ? "" : cwd, arg);
    }
    if (n >= sizeof path) {
        errno = ENAMETOOLONG;
        return -1;
    }
    for (;;) {
        n = strlen(path);
        if (n > 0 && path[n - 1] == '/')
            path[n - 1] = '\0';
        else if (n > 1 && strcmp(path + n - 2, "/.") == 0)
            path[n - 2] = '\0';
        else
            break;
    }
    struct stat st;
    if (stat(path[0] != '\0' ? path : "/", &st) != 0)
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

static void project_file(char *out, size_t size)
{
    snprintf(out, size, "%s/%s", app.root, IDE_PROJECT_FILE);
}

// ---- .project: load and save -----------------------------------------------------------

static void load_project(void)
{
    ide_project_free(&app.proj);
    char path[IDE_PATH_MAX + 16];
    project_file(path, sizeof path);
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        if (errno != ENOENT)
            fprintf(stderr, "ide: can't read %s: %s\n", path, strerror(errno));
        return;
    }
    char *buf = malloc(PROJECT_MAX + 1);
    size_t n = buf != NULL ? fread(buf, 1, PROJECT_MAX + 1, fp) : 0;
    fclose(fp);
    if (buf == NULL || n > PROJECT_MAX)
        fprintf(stderr, "ide: %s: %s\n", path, buf == NULL ? "out of memory" : "too big, ignored");
    else if (ide_project_parse(&app.proj, buf, n, path) != 0)
        fprintf(stderr, "ide: %s: out of memory while reading\n", path);
    free(buf);
}

static void clear_list(char ***v, int *n)
{
    for (int i = 0; i < *n; i++)
        free((*v)[i]);
    free(*v);
    *v = NULL;
    *n = 0;
}

// app.proj's tabs, active and expanded from the live state.
static void snapshot(void)
{
    ide_project *p = &app.proj;
    clear_list(&p->tabs, &p->ntabs);
    clear_list(&p->expanded, &p->nexpanded);
    p->active = -1;
    int sel = ide_tab_selected();
    for (int i = 0; i < ide_tab_count(); i++) {
        char rel[IDE_PATH_MAX];
        const char *path = ide_tab_at(i)->path;
        if (ide_rel_path(app.root, path, rel, sizeof rel) != 0 || rel[0] == '\0')
            continue;   // a file outside the project can't be kept
        int at = -1;    // an editor and a viewer of one file are one entry
        for (int k = 0; k < p->ntabs && at < 0; k++)
            if (strcmp(p->tabs[k], rel) == 0)
                at = k;
        if (at < 0 && ide_project_add_tab(p, rel) == 0)
            at = p->ntabs - 1;
        if (i == sel)
            p->active = at;
    }
    ide_tree_collect_expanded(p);
}

// Write .project in place (FatFs can't rename over a file). A failure (the project is in
// /sys, a full card) is logged, not shown: the project itself still works.
static void write_project(void)
{
    char path[IDE_PATH_MAX + 16];
    project_file(path, sizeof path);
    char *text = ide_project_format(&app.proj);
    if (text == NULL) {
        fprintf(stderr, "ide: can't write %s: out of memory\n", path);
        return;
    }
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "ide: can't write %s: %s\n", path, strerror(errno));
    } else {
        if (fputs(text, fp) < 0 || fclose(fp) != 0)
            fprintf(stderr, "ide: can't write %s: %s\n", path, strerror(errno));
    }
    free(text);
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
    snapshot();
    write_project();
    ide_tab_drop_all();
    ide_tree_close_root();
    ide_project_free(&app.proj);
    app.open = false;
    app.root[0] = app.name[0] = '\0';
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
    const char *s = strrchr(path, '/');
    snprintf(app.name, sizeof app.name, "%s", s != NULL && s[1] != '\0' ? s + 1 : "/");
    load_project();
    if (ide_tree_open_root() != 0) {
        ide_error("read", app.root, errno != 0 ? errno : EIO);
        ide_project_free(&app.proj);
        app.root[0] = app.name[0] = '\0';
        return false;
    }
    app.open = true;
    ide_recent_push(&app.recent, app.root);
    recent_changed();
    show_state(true);
    ide_tree_restore_expanded(&app.proj);
    for (int i = 0; i < app.proj.ntabs; i++) {
        char p[IDE_PATH_MAX];
        struct stat st;
        if ((size_t)snprintf(p, sizeof p, "%s/%s", app.root, app.proj.tabs[i]) < sizeof p
            && stat(p, &st) == 0 && S_ISREG(st.st_mode))
            ide_tab_open_quiet(p);
    }
    int a = app.proj.active;
    if (a >= 0 && a < app.proj.ntabs) {   // opening an open file selects it
        char p[IDE_PATH_MAX];
        if ((size_t)snprintf(p, sizeof p, "%s/%s", app.root, app.proj.tabs[a]) < sizeof p) {
            for (int i = 0; i < ide_tab_count(); i++)
                if (strcmp(ide_tab_at(i)->path, p) == 0) {
                    ide_tab_open_quiet(p);
                    break;
                }
        }
    }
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

void ide_proj_new(void)
{
    if (!ide_proj_close())   // before anything is made: Cancel leaves no folder behind
        return;
    char parent[IDE_PATH_MAX] = "";
    if (ui_file_dialog_run(app.win, UI_FILE_FOLDER, "Where to create the project", NULL, parent,
                           sizeof parent) != UI_ID_OK)
        return;
    char name[80], dir[IDE_PATH_MAX], init[80] = "";
    for (;;) {
        if (ui_input_box_run(app.win, "New Project", "Project name:", init, 0, name, sizeof name)
            != UI_ID_OK)
            return;
        snprintf(init, sizeof init, "%s", name);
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
    char proj[IDE_PATH_MAX + 16], main_lua[IDE_PATH_MAX + 16];
    snprintf(proj, sizeof proj, "%s/%s", dir, IDE_PROJECT_FILE);
    snprintf(main_lua, sizeof main_lua, "%s/main.lua", dir);
    char hello[200], *w = hello;
    w += snprintf(w, sizeof hello, "print(\"Hello from ");
    for (const char *c = name; *c != '\0' && w < hello + sizeof hello - 16; c++) {
        if (*c == '"' || *c == '\\')
            *w++ = '\\';
        *w++ = *c;
    }
    snprintf(w, (size_t)(hello + sizeof hello - w), "!\")\n");
    ide_project p;
    ide_project_init(&p);
    char *text = ide_project_format(&p);
    ide_project_free(&p);
    int err = 0;
    if (text == NULL)
        err = ENOMEM;
    else if (mkdir(dir, 0777) != 0)
        err = errno;
    else if (!write_new(proj, text) || !write_new(main_lua, hello))
        err = errno != 0 ? errno : EIO;
    free(text);
    if (err != 0) {   // nothing half-made stays
        unlink(proj);
        unlink(main_lua);
        rmdir(dir);
        ide_error("create", dir, err);
        return;
    }
    if (ide_proj_open(dir))
        ide_tab_open_quiet(main_lua);
}

// ---- Properties -----------------------------------------------------------------------

void ide_proj_properties(void)
{
    if (!app.open)
        return;
    char main_file[IDE_PATH_MAX], args[IDE_PATH_MAX];
    for (;;) {
        if (ui_input_box_run(app.win, "Project Properties", "Main file (in the project folder):",
                             app.proj.main, 0, main_file, sizeof main_file) != UI_ID_OK)
            return;
        if (ide_project_path_ok(main_file))
            break;
        ui_message_box_run(app.win, "IDE", "The main file must be a relative path inside the project, without \"..\".",
                           UI_MB_OK | UI_MB_ERROR);
    }
    if (ui_input_box_run(app.win, "Project Properties", "Arguments (split on blanks):", app.proj.args, 0,
                         args, sizeof args) != UI_ID_OK)
        return;
    strcpy(app.proj.main, main_file);
    strcpy(app.proj.args, args);
    snapshot();
    write_project();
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
    ide_project_init(&app.proj);
    ide_recent_load(&app.recent, &cfg_ops);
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
    char v[ACE_CONFIG_VALUE_MAX + 1] = "";
    struct stat st;
    if (ace_config_get("ide", "reopen", "0", v, sizeof v) == 0 && strcmp(v, "1") == 0
        && app.recent.n > 0 && stat(app.recent.path[0], &st) == 0 && S_ISDIR(st.st_mode)) {
        char path[IDE_PATH_MAX];
        snprintf(path, sizeof path, "%s", app.recent.path[0]);
        if (ide_proj_open(path))
            return;
    }
    show_state(false);
}
