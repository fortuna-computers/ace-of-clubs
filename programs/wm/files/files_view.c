// files_view.c: see files_view.h.
#include "files_view.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "fmt_util.h"
#include "ui_fileicons.h"

// ---- Reading a folder ---------------------------------------------------------------

static void free_entries(fv_entry *e, int n)
{
    for (int i = 0; i < n; i++)
        free(e[i].name);
    free(e);
}

// Fill is_dir, and for the list (full) is_exec, size and mtime too, from d_type and stat.
static void entry_fill(const char *dir, const struct dirent *de, bool full, fv_entry *e)
{
    e->is_dir = de->d_type == DT_DIR;
    if (de->d_type != DT_UNKNOWN && !full)
        return;
    char path[FP_PATH_MAX];
    struct stat st;
    if (fp_join(path, sizeof path, dir, de->d_name) != 0 || stat(path, &st) != 0)
        return;
    e->is_dir = S_ISDIR(st.st_mode);
    if (e->is_dir)
        return;
    e->is_exec = (st.st_mode & S_IXUSR) != 0;
    e->size = st.st_size;
    e->mtime = st.st_mtime;
}

// The entries of dir, sorted. -1 and errno on failure (nothing is kept).
static int scan(const char *dir, bool dirs_only, int col, bool desc, fv_entry **out, int *n_out)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return -1;
    fv_entry *e = NULL;
    int n = 0, cap = 0, err = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        fv_entry ent = { 0 };
        entry_fill(dir, de, !dirs_only, &ent);
        if (dirs_only && !ent.is_dir)
            continue;
        if (n == cap) {
            fv_entry *g = realloc(e, (size_t)(cap ? cap * 2 : 32) * sizeof *e);
            if (g == NULL) {
                err = ENOMEM;
                break;
            }
            e = g;
            cap = cap ? cap * 2 : 32;
        }
        e[n].name = strdup(de->d_name);
        if (e[n].name == NULL) {
            err = ENOMEM;
            break;
        }
        ent.name = e[n].name;
        e[n] = ent;
        n++;
    }
    closedir(d);
    if (err != 0) {
        free_entries(e, n);
        errno = err;
        return -1;
    }
    fs_sort(e, n, col, desc);
    *out = e;
    *n_out = n;
    return 0;
}

// ---- The tree -------------------------------------------------------------------------

static ui_tree_node *add_folder(fview *v, ui_tree_node *parent, const char *name, int icon)
{
    ui_tree_node *n = ui_tree_add(v->tree, parent, name, 0);
    if (n == NULL)
        return NULL;
    ui_tree_set_icon(v->tree, n, icon);
    ui_tree_set_expandable(v->tree, n, true);
    return n;
}

// The RAM drive has a chip, the other volumes a drive.
static int root_icon(const char *name)
{
    return strcmp(name, "tmp") == 0 ? ui_fileicon_ram() : ui_fileicon_drive();
}

int fv_roots(fview *v)
{
    fv_entry *e;
    int n;
    if (scan("/", false, FS_NAME, false, &e, &n) < 0)
        return -1;
    // "home" stands for $HOME; it is recognized by its pointer, never by its text.
    const char *home = getenv("HOME");
    struct stat st;
    v->home = NULL;
    v->home_path[0] = '\0';
    if (home != NULL && home[0] == '/' && strlen(home) < FP_PATH_MAX
        && fp_under_home(home, home) && stat(home, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(v->home_path, sizeof v->home_path, "%s", home);
        v->home = add_folder(v, NULL, "home", ui_fileicon_home());
    }
    for (int i = 0; i < n; i++)
        if (strcmp(e[i].name, "mq") != 0)
            add_folder(v, NULL, e[i].name, root_icon(e[i].name));
    free_entries(e, n);
    return 0;
}

int fv_refresh_roots(fview *v)
{
    fv_entry *e;
    int n;
    if (scan("/", false, FS_NAME, false, &e, &n) < 0)
        return -1;
    int top = ui_tree_child_count(v->tree, NULL);
    const char **cur = malloc((size_t)(n + 1) * sizeof *cur);
    bool *add = malloc((size_t)(n + 1) * sizeof *add);
    const char **old = malloc((size_t)(top + 1) * sizeof *old);
    bool *drop = malloc((size_t)(top + 1) * sizeof *drop);
    ui_tree_node **nodes = malloc((size_t)(top + 1) * sizeof *nodes);
    if (cur == NULL || add == NULL || old == NULL || drop == NULL || nodes == NULL) {
        free(cur); free(add); free(old); free(drop); free(nodes);
        free_entries(e, n);
        errno = ENOMEM;
        return -1;
    }
    int n_cur = 0, n_old = 0;
    for (int i = 0; i < n; i++)
        if (strcmp(e[i].name, "mq") != 0)
            cur[n_cur++] = e[i].name;
    for (int i = 0; i < top; i++) {
        ui_tree_node *c = ui_tree_child(v->tree, NULL, i);
        if (c == v->home && v->home != NULL)
            continue;
        nodes[n_old] = c;
        old[n_old++] = ui_tree_text(v->tree, c);
    }
    fp_roots_diff(old, n_old, cur, n_cur, drop, add);
    for (int i = 0; i < n_old; i++)
        if (drop[i])
            ui_tree_remove(v->tree, nodes[i]);
    // The kept roots are in "/"'s order, so inserting the new ones in order puts
    // each at its place (all the names before it are there by then).
    int first = v->home != NULL ? 1 : 0;
    for (int j = 0; j < n_cur; j++) {
        if (!add[j])
            continue;
        ui_tree_node *node = ui_tree_insert(v->tree, NULL, first + j, cur[j], 0);
        if (node != NULL) {
            ui_tree_set_icon(v->tree, node, root_icon(cur[j]));
            ui_tree_set_expandable(v->tree, node, true);
        }
    }
    free(cur); free(add); free(old); free(drop); free(nodes);
    free_entries(e, n);
    return 0;
}

int fv_fill_node(fview *v, ui_tree_node *node)
{
    char path[FP_PATH_MAX];
    fv_entry *e;
    int n;
    if (fv_node_path(v, node, path, sizeof path) < 0 || scan(path, true, FS_NAME, false, &e, &n) < 0)
        return 0;
    int added = 0;
    for (int i = 0; i < n; i++)
        if (add_folder(v, node, e[i].name, ui_fileicon_folder()) != NULL)
            added++;
    free_entries(e, n);
    return added;
}

int fv_node_path(fview *v, ui_tree_node *node, char *out, size_t size)
{
    // Walk up to the root, then write the names from the root down.
    ui_tree_node *chain[64];
    int depth = 0;
    for (ui_tree_node *p = node; p != NULL; p = ui_tree_parent(v->tree, p)) {
        if (depth == 64) {
            errno = ENAMETOOLONG;
            return -1;
        }
        chain[depth++] = p;
    }
    out[0] = '\0';
    size_t len = 0;
    while (depth > 0) {
        ui_tree_node *n = chain[--depth];
        const char *name = ui_tree_text(v->tree, n);
        int w = n == v->home && v->home != NULL
                    ? snprintf(out + len, size - len, "%s", v->home_path)
                    : snprintf(out + len, size - len, "/%s", name != NULL ? name : "");
        if (w < 0 || (size_t)w >= size - len) {
            errno = ENAMETOOLONG;
            return -1;
        }
        len += (size_t)w;
    }
    return 0;
}

static ui_tree_node *child_named(fview *v, ui_tree_node *parent, const char *name, size_t len)
{
    int count = ui_tree_child_count(v->tree, parent);
    for (int i = 0; i < count; i++) {
        ui_tree_node *c = ui_tree_child(v->tree, parent, i);
        if (c == v->home && v->home != NULL)
            continue;   // a volume named "home" is not the home root
        const char *t = ui_tree_text(v->tree, c);
        if (t != NULL && strlen(t) == len && strncmp(t, name, len) == 0)
            return c;
    }
    return NULL;
}

// The node of path; with expand false nothing is opened and a missing node is
// NULL. A path under $HOME is walked from the home root when from_home is true.
static ui_tree_node *find_node(fview *v, const char *path, bool expand, bool from_home)
{
    ui_tree_node *node = NULL;
    const char *p = path;
    if (from_home && fp_under_home(v->home != NULL ? v->home_path : NULL, path)) {
        node = v->home;
        p = fp_home_rest(v->home_path, path);
    }
    while (*p == '/')
        p++;
    if (*p == '\0')
        return node;
    while (*p != '\0') {
        size_t len = strcspn(p, "/");
        if (expand && node != NULL && ui_tree_child_count(v->tree, node) == 0)
            ui_tree_expand(v->tree, node, true);   // UI_EXPAND fills it
        node = child_named(v, node, p, len);
        if (node == NULL)
            return NULL;
        p += len;
        while (*p == '/')
            p++;
    }
    return node;
}

ui_tree_node *fv_find_node(fview *v, const char *path)
{
    return find_node(v, path, true, true);
}

static void refill(fview *v, ui_tree_node *node)
{
    ui_tree_remove_children(v->tree, node);
    int added = fv_fill_node(v, node);
    ui_tree_set_expandable(v->tree, node, added > 0);
}

void fv_refresh_tree(fview *v, const char *path)
{
    ui_tree_node *node = fv_find_node(v, path);
    if (node == NULL)
        return;
    refill(v, node);
    // Under $HOME the volume's copy ("sd > home > ...") shows the same folder:
    // refresh it too, but only when it is already open; never open branches.
    if (fp_under_home(v->home != NULL ? v->home_path : NULL, path)) {
        ui_tree_node *copy = find_node(v, path, false, false);
        if (copy != NULL && copy != node && ui_tree_is_expanded(v->tree, copy))
            refill(v, copy);
    }
}

// ---- The list ----------------------------------------------------------------------------

// "name<TAB>size<TAB>date": the list's columns (a folder has no size).
static void row_text(const fv_entry *e, char *out, size_t size)
{
    char sz[24] = "", date[24];
    if (!e->is_dir)
        fmt_size(e->size, sz, sizeof sz);
    fmt_date(e->mtime, date, sizeof date);
    snprintf(out, size, "%s\t%s\t%s", e->name, sz, date);
}

static void add_row(fview *v, int i)
{
    char text[FP_NAME_MAX + 48];
    const fv_entry *e = &v->e[i];
    row_text(e, text, sizeof text);
    int row = ui_list_add(v->list, text, i);
    if (row < 0) {
        // Not valid UTF-8: show '?' for the bytes that are not ASCII in the name.
        char fixed[FP_NAME_MAX + 1];
        snprintf(fixed, sizeof fixed, "%s", e->name);
        for (char *c = fixed; *c; c++)
            if ((unsigned char)*c >= 0x80)
                *c = '?';
        fv_entry shown = *e;
        shown.name = fixed;
        row_text(&shown, text, sizeof text);
        row = ui_list_add(v->list, text, i);
    }
    if (row >= 0)
        ui_list_set_icon(v->list, row, e->is_dir ? ui_fileicon_folder()
                                       : ui_fileicon_type(ui_file_kind_of(e->name, e->is_exec)));
}

// The names of the selected rows (nkeep of them, malloc'd; NULL on ENOMEM or none).
static char **selected_names(fview *v, int *nkeep)
{
    int rows = ui_list_count(v->list);
    char **keep = calloc((size_t)rows + 1, sizeof *keep);
    *nkeep = 0;
    for (int i = 0; keep != NULL && i < rows; i++)
        if (ui_list_is_selected(v->list, i)) {
            int idx = (int)ui_list_data(v->list, i);
            if (idx >= 0 && idx < v->n && (keep[*nkeep] = strdup(v->e[idx].name)) != NULL)
                (*nkeep)++;
        }
    return keep;
}

// Rows from v->e, then the names in keep selected again (and freed).
static void fill_rows(fview *v, char **keep, int nkeep)
{
    ui_list_clear(v->list);
    for (int i = 0; i < v->n; i++)
        add_row(v, i);
    for (int k = 0; k < nkeep; k++) {
        for (int i = 0; i < v->n; i++)
            if (strcmp(v->e[i].name, keep[k]) == 0)
                ui_list_select(v->list, i, true);   // row i is entry i
        free(keep[k]);
    }
    free(keep);
}

int fv_show(fview *v, const char *path)
{
    fv_entry *e;
    int n;
    if (scan(path, false, v->sort_col, v->sort_desc, &e, &n) < 0)
        return -1;
    char **keep = NULL;
    int nkeep = 0;
    if (strcmp(path, v->cwd) == 0)
        keep = selected_names(v, &nkeep);
    free_entries(v->e, v->n);
    v->e = e;
    v->n = n;
    snprintf(v->cwd, sizeof v->cwd, "%s", path);
    fill_rows(v, keep, nkeep);
    return 0;
}

void fv_sort(fview *v, int col, bool desc)
{
    int nkeep;
    char **keep = selected_names(v, &nkeep);
    v->sort_col = col;
    v->sort_desc = desc;
    fs_sort(v->e, v->n, col, desc);
    fill_rows(v, keep, nkeep);
}

int fv_row_path(fview *v, int row, char *out, size_t size, bool *is_dir)
{
    if (row < 0 || row >= ui_list_count(v->list))
        return -1;
    int idx = (int)ui_list_data(v->list, row);
    if (idx < 0 || idx >= v->n)
        return -1;
    if (is_dir != NULL)
        *is_dir = v->e[idx].is_dir;
    return fp_join(out, size, v->cwd, v->e[idx].name);
}

bool fv_select_name(fview *v, const char *name)
{
    int rows = ui_list_count(v->list);
    for (int i = 0; i < rows; i++) {
        int idx = (int)ui_list_data(v->list, i);
        if (idx >= 0 && idx < v->n && strcmp(v->e[idx].name, name) == 0) {
            ui_list_select_none(v->list);
            ui_list_select(v->list, i, true);
            ui_list_show(v->list, i);
            return true;
        }
    }
    return false;
}

char **fv_targets(fview *v, bool from_tree, int *n_out)
{
    *n_out = 0;
    int count = 0;
    int rows = ui_list_count(v->list);
    ui_tree_node *node = from_tree ? ui_tree_selected(v->tree) : NULL;
    if (from_tree)
        count = node != NULL;
    else
        for (int i = 0; i < rows; i++)
            count += ui_list_is_selected(v->list, i);
    if (count == 0)
        return NULL;
    char **out = malloc((size_t)count * (sizeof *out + FP_PATH_MAX));
    if (out == NULL)
        return NULL;
    char *strings = (char *)(out + count);
    int k = 0;
    if (from_tree) {
        if (fv_node_path(v, node, strings, FP_PATH_MAX) == 0)
            out[k++] = strings;
    } else {
        for (int i = 0; i < rows && k < count; i++) {
            char *s = strings + (size_t)k * FP_PATH_MAX;
            if (ui_list_is_selected(v->list, i) && fv_row_path(v, i, s, FP_PATH_MAX, NULL) == 0)
                out[k++] = s;
        }
    }
    if (k == 0) {
        free(out);
        errno = ENAMETOOLONG;
        return NULL;
    }
    *n_out = k;
    return out;
}

void fv_status(fview *v, char *out, size_t size)
{
    int rows = ui_list_count(v->list), selected = 0, first = -1;
    for (int i = 0; i < rows; i++)
        if (ui_list_is_selected(v->list, i)) {
            if (first < 0)
                first = i;
            selected++;
        }
    if (selected == 0) {
        snprintf(out, size, "%d item%s", rows, rows == 1 ? "" : "s");
        return;
    }
    char path[FP_PATH_MAX];
    bool is_dir = false;
    struct stat st;
    if (selected == 1 && fv_row_path(v, first, path, sizeof path, &is_dir) == 0 && !is_dir
        && stat(path, &st) == 0) {
        const char *name = strrchr(path, '/') + 1;
        char sz[24];
        fmt_size(st.st_size, sz, sizeof sz);
        snprintf(out, size, "%s  %s", name, sz);
        return;
    }
    snprintf(out, size, "%d selected", selected);
}

void fv_free(fview *v)
{
    free_entries(v->e, v->n);
    v->e = NULL;
    v->n = 0;
}
