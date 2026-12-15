// ide_tree.c -- the project tree: the folder's files, loaded as folders open,
// opened in tabs on Enter or a double-click, and its right-click menu (New
// File, New Folder, Rename, Delete). A node's path is its texts from the root
// (the root node stands for app.root); its data says folder or file.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ide.h"
#include "ide_util.h"

enum { NODE_FOLDER = 1, NODE_FILE = 2 };
enum { T_NEW_FILE = 1, T_NEW_FOLDER, T_RENAME, T_DELETE };

#define MAX_DEPTH 64

static ui_tree_node *root_node(void)
{
    return ui_tree_child(app.tree, NULL, 0);
}

static bool is_folder(ui_tree_node *n)
{
    return ui_tree_data(app.tree, n) == NODE_FOLDER;
}

// The node's absolute path; -1 when it doesn't fit.
static int node_path(ui_tree_node *node, char *out, size_t size)
{
    ui_tree_node *chain[MAX_DEPTH];
    int depth = 0;
    for (ui_tree_node *p = node; p != NULL && p != root_node(); p = ui_tree_parent(app.tree, p)) {
        if (depth == MAX_DEPTH)
            return -1;
        chain[depth++] = p;
    }
    size_t len = (size_t)snprintf(out, size, "%s", app.root);
    while (depth > 0 && len < size)
        len += (size_t)snprintf(out + len, size - len, "/%s", ui_tree_text(app.tree, chain[--depth]));
    return len < size ? 0 : -1;
}

// The node for an absolute path, among the nodes loaded; NULL when none.
static ui_tree_node *find_node(const char *path)
{
    size_t rl = strlen(app.root);
    if (strncmp(path, app.root, rl) != 0 || (path[rl] != '\0' && path[rl] != '/'))
        return NULL;
    ui_tree_node *node = root_node();
    const char *p = path + rl;
    while (node != NULL && *p == '/') {
        p++;
        size_t len = strcspn(p, "/");
        ui_tree_node *next = NULL;
        int count = ui_tree_child_count(app.tree, node);
        for (int i = 0; i < count && next == NULL; i++) {
            ui_tree_node *c = ui_tree_child(app.tree, node, i);
            const char *t = ui_tree_text(app.tree, c);
            if (strlen(t) == len && strncmp(t, p, len) == 0)
                next = c;
        }
        node = next;
        p += len;
    }
    return node;
}

// Add the folder's shown entries under node, folders first. The count, or -1 (a box said why).
static int fill(ui_tree_node *node)
{
    char dir[IDE_PATH_MAX];
    if (node_path(node, dir, sizeof dir) != 0) {
        ide_error("read", "a folder: path too long", 0);
        return -1;
    }
    DIR *d = opendir(dir[0] != '\0' ? dir : "/");   // root "" is "/"
    if (d == NULL) {
        ide_error("read", dir, errno);
        return -1;
    }
    ide_entry *e = NULL;
    size_t n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!ide_tree_shown(de->d_name))
            continue;
        char path[IDE_PATH_MAX];
        struct stat st;
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, de->d_name) >= sizeof path
            || stat(path, &st) != 0) {
            fprintf(stderr, "ide: skipping %s/%s: %s\n", dir, de->d_name,
                    errno != 0 ? strerror(errno) : "path too long");
            continue;
        }
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 32;
            ide_entry *ne = realloc(e, nc * sizeof *e);
            if (ne == NULL)
                break;
            e = ne;
            cap = nc;
        }
        e[n].name = strdup(de->d_name);
        e[n].dir = S_ISDIR(st.st_mode);
        if (e[n].name != NULL)
            n++;
    }
    closedir(d);
    ide_tree_sort(e, n);
    for (size_t i = 0; i < n; i++) {
        ui_tree_node *c = ui_tree_add(app.tree, node, e[i].name, e[i].dir ? NODE_FOLDER : NODE_FILE);
        if (c != NULL && e[i].dir)
            ui_tree_set_expandable(app.tree, c, true);
        free(e[i].name);
    }
    free(e);
    return (int)n;
}

static void on_expand(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    fill(arg);
}

static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_tree_node *n = ui_tree_selected(app.tree);
    char path[IDE_PATH_MAX];
    // Folders: a double-click toggles them already, the arrow keys open and close them.
    if (n != NULL && !is_folder(n) && node_path(n, path, sizeof path) == 0)
        ide_tab_open(path);
}

// ---- Refresh ---------------------------------------------------------------------

typedef struct {
    char **path;
    int n, cap;
} path_list;

static void list_add(path_list *l, const char *p)
{
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 16;
        char **np = realloc(l->path, (size_t)nc * sizeof *np);
        if (np == NULL)
            return;
        l->path = np;
        l->cap = nc;
    }
    if ((l->path[l->n] = strdup(p)) != NULL)
        l->n++;
}

// The open folders below node, parents before their children.
static void collect_expanded(ui_tree_node *node, path_list *l)
{
    int count = ui_tree_child_count(app.tree, node);
    for (int i = 0; i < count; i++) {
        ui_tree_node *c = ui_tree_child(app.tree, node, i);
        char p[IDE_PATH_MAX];
        if (is_folder(c) && ui_tree_is_expanded(app.tree, c) && node_path(c, p, sizeof p) == 0) {
            list_add(l, p);
            collect_expanded(c, l);
        }
    }
}

void ide_tree_refresh(void)
{
    ui_tree_node *root = root_node();
    path_list open = { 0 };
    collect_expanded(root, &open);
    char sel[IDE_PATH_MAX] = "";
    ui_tree_node *s = ui_tree_selected(app.tree);
    if (s != NULL)
        node_path(s, sel, sizeof sel);
    ui_tree_remove_children(app.tree, root);
    fill(root);
    ui_tree_expand(app.tree, root, true);
    for (int i = 0; i < open.n; i++) {
        ui_tree_node *n = find_node(open.path[i]);
        if (n != NULL)
            ui_tree_expand(app.tree, n, true);   // UI_EXPAND fills it
        free(open.path[i]);
    }
    free(open.path);
    ui_tree_node *n = sel[0] != '\0' ? find_node(sel) : NULL;
    ui_tree_select(app.tree, n != NULL ? n : root);
}

// ---- The right-click menu --------------------------------------------------------

// Select and show path's node (after a refresh).
static void select_path(const char *path)
{
    ui_tree_node *n = find_node(path);
    if (n != NULL) {
        ui_tree_select(app.tree, n);
        ui_tree_show(app.tree, n);
    }
}

// The folder that new things go in: the selected folder, a selected file's folder, else the root.
static ui_tree_node *target_folder(void)
{
    ui_tree_node *n = ui_tree_selected(app.tree);
    if (n == NULL)
        return root_node();
    return is_folder(n) ? n : ui_tree_parent(app.tree, n);
}

// Ask a name: false when cancelled or refused (a box said why).
static bool ask_name(const char *title, const char *initial, char *out, size_t size)
{
    if (ui_input_box_run(app.win, title, "Name:", initial, 0, out, size) != UI_ID_OK)
        return false;
    if (out[0] == '\0' || strchr(out, '/') != NULL || strcmp(out, ".") == 0 || strcmp(out, "..") == 0) {
        ui_message_box_run(app.win, "IDE", "A name can't be empty, \".\", \"..\" or hold a \"/\".",
                           UI_MB_OK | UI_MB_ERROR);
        return false;
    }
    return true;
}

// Ask a name for something new in the target folder; its path in out.
static bool new_path(const char *title, char *out, size_t size)
{
    char dir[IDE_PATH_MAX], name[128];
    if (node_path(target_folder(), dir, sizeof dir) != 0 || !ask_name(title, "", name, sizeof name))
        return false;
    if ((size_t)snprintf(out, size, "%s/%s", dir, name) >= size) {
        ide_error("create", name, ENAMETOOLONG);
        return false;
    }
    return true;
}

void ide_tree_new_file(void)
{
    char path[IDE_PATH_MAX];
    if (!new_path("New File", path, sizeof path))
        return;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        ide_error("create", path, errno);
        return;
    }
    close(fd);
    ide_tree_refresh();
    select_path(path);
    ide_tab_open(path);
}

static void new_folder(void)
{
    char path[IDE_PATH_MAX];
    if (!new_path("New Folder", path, sizeof path))
        return;
    if (mkdir(path, 0777) != 0) {
        ide_error("create", path, errno);
        return;
    }
    ide_tree_refresh();
    select_path(path);
}

static void rename_node(ui_tree_node *n)
{
    char from[IDE_PATH_MAX], to[IDE_PATH_MAX], name[128];
    if (n == root_node() || node_path(n, from, sizeof from) != 0
        || !ask_name("Rename", ui_tree_text(app.tree, n), name, sizeof name))
        return;
    size_t dirlen = (size_t)(strrchr(from, '/') - from);
    if ((size_t)snprintf(to, sizeof to, "%.*s/%s", (int)dirlen, from, name) >= sizeof to) {
        ide_error("rename", from, ENAMETOOLONG);
        return;
    }
    if (strcmp(from, to) == 0)
        return;
    struct stat st;
    // A case-only rename on FAT "exists" too: let it through.
    if (strcasecmp(from, to) != 0 && stat(to, &st) == 0) {
        ide_error("rename", to, EEXIST);
        return;
    }
    if (rename(from, to) != 0) {
        ide_error("rename", from, errno);
        return;
    }
    ide_tab_renamed(from, to);
    ide_tree_refresh();
    select_path(to);
}

static void delete_node(ui_tree_node *n)
{
    char path[IDE_PATH_MAX], q[IDE_PATH_MAX + 16];
    if (n == root_node() || node_path(n, path, sizeof path) != 0)
        return;
    snprintf(q, sizeof q, "Delete %s?", path);
    if (ui_message_box_run(app.win, "Delete", q, UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2) != UI_ID_YES)
        return;
    if (is_folder(n)) {
        if (rmdir(path) != 0) {
            if (errno == ENOTEMPTY || errno == EEXIST)
                ide_error("delete", path, ENOTEMPTY);
            else
                ide_error("delete", path, errno);
            return;
        }
    } else {
        if (unlink(path) != 0) {
            ide_error("delete", path, errno);
            return;
        }
        ide_tab_deleted(path);
    }
    ide_tree_refresh();
}

static void on_context(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)user;
    const ui_context *c = arg;
    bool can = ui_tree_selected(app.tree) != NULL && ui_tree_selected(app.tree) != root_node();
    const uint8_t OFF = WM_MENU_DISABLED;
    wm_menu_item items[] = {
        { 0, 0, T_NEW_FILE, 0, 0, "New File..." },
        { 0, 0, T_NEW_FOLDER, 0, 0, "New Folder..." },
        { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 0, can ? 0 : OFF, T_RENAME, 0, 0, "Rename..." },
        { 0, can ? 0 : OFF, T_DELETE, 0, 0, "Delete" },
    };
    ui_popup_menu(w, c->x, c->y, items, sizeof items / sizeof items[0]);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    ui_tree_node *n = ui_tree_selected(app.tree);
    switch (*(int *)arg) {
    case T_NEW_FILE: ide_tree_new_file(); break;
    case T_NEW_FOLDER: new_folder(); break;
    case T_RENAME: if (n != NULL) rename_node(n); break;
    case T_DELETE: if (n != NULL) delete_node(n); break;
    }
}

int ide_tree_init(void)
{
    ui_on(app.tree, UI_EXPAND, on_expand, NULL);
    ui_on(app.tree, UI_ACTIVATE, on_activate, NULL);
    ui_on(app.tree, UI_CONTEXT, on_context, NULL);
    ui_on(app.tree, UI_MENU, on_menu, NULL);
    return 0;
}

int ide_tree_open_root(void)
{
    ui_tree_node *root = ui_tree_add(app.tree, NULL, app.name, NODE_FOLDER);
    if (root == NULL)
        return -1;
    ui_tree_set_expandable(app.tree, root, true);
    ui_tree_expand(app.tree, root, true);
    ui_tree_select(app.tree, root);
    return 0;
}

void ide_tree_close_root(void)
{
    ui_tree_node *root = root_node();
    if (root != NULL)
        ui_tree_remove(app.tree, root);
}

// The open folders as paths relative to the project, parents first.
void ide_tree_collect_expanded(ide_project *p)
{
    path_list open = { 0 };
    collect_expanded(root_node(), &open);
    for (int i = 0; i < open.n; i++) {
        char rel[IDE_PATH_MAX];
        if (ide_rel_path(app.root, open.path[i], rel, sizeof rel) == 0 && rel[0] != '\0'
            && ide_project_add_expanded(p, rel) != 0)
            fprintf(stderr, "ide: can't keep %s as open in .project: %s\n", rel, strerror(errno));
        free(open.path[i]);
    }
    free(open.path);
}

void ide_tree_restore_expanded(const ide_project *p)
{
    for (int i = 0; i < p->nexpanded; i++) {
        char path[IDE_PATH_MAX];
        if ((size_t)snprintf(path, sizeof path, "%s/%s", app.root, p->expanded[i]) >= sizeof path)
            continue;
        ui_tree_node *n = find_node(path);
        if (n != NULL && is_folder(n))
            ui_tree_expand(app.tree, n, true);   // UI_EXPAND fills it
    }
}
