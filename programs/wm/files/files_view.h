// files_view.h: the file manager's two panes over the file system: the tree
// of folders and the list of the current folder's contents. A tree node's
// path is built from the names of the node and its ancestors (a root is a
// volume: "sys" is "/sys"), so nodes carry no data of their own.
#ifndef FILES_VIEW_H
#define FILES_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <time.h>

#include "files_path.h"
#include "files_sort.h"
#include "ui.h"


typedef struct {
    ui_widget *tree, *list;
    char cwd[FP_PATH_MAX];    // the folder the list shows
    fv_entry *e;              // its entries; a list row's data is the index
    int n;
    int sort_col;             // FS_*: the column the list is sorted by
    bool sort_desc;
    ui_tree_node *home;       // the "home" root (NULL when $HOME is not a folder)
    char home_path[FP_PATH_MAX];
} fview;

// The roots of the tree: "home" first when $HOME is a folder, then every entry
// of "/" but "mq". 0, or -1 and errno.
int fv_roots(fview *v);
// UI_EXPAND: add the subfolders of n, sorted. Returns how many were added
// (0 makes the node a leaf).
int fv_fill_node(fview *v, ui_tree_node *n);
// Read "/" again: add the volume roots that appeared (a RAM drive, a card) in
// its order and remove those that went away; the others keep their state. 0, or
// -1 and errno.
int fv_refresh_roots(fview *v);
// The absolute path of a node. -1 and ENAMETOOLONG.
int fv_node_path(fview *v, ui_tree_node *n, char *out, size_t size);
// The node of a folder, opening its ancestors on the way; NULL for "/", a
// path that isn't in the tree, or a failed expansion.
ui_tree_node *fv_find_node(fview *v, const char *path);
// Make path the current folder and fill the list (folders first, then files, in the
// order v->sort_col and v->sort_desc give). The rows selected stay selected when path is the folder
// already shown. -1 and errno (the old view stays) if path can't be read.
int fv_show(fview *v, const char *path);
// Sort the list by column col (FS_*) and refill it without reading the folder again;
// the rows selected stay selected.
void fv_sort(fview *v, int col, bool desc);
// Read the subfolders of path again under its tree node (its children
// collapse). Nothing happens when path has no node.
void fv_refresh_tree(fview *v, const char *path);
// Row's absolute path (and whether it is a folder). -1 for a bad row.
int fv_row_path(fview *v, int row, char *out, size_t size, bool *is_dir);
// Select the row named name (only it) and scroll to it; false if none.
bool fv_select_name(fview *v, const char *name);
// The paths of the selected rows (or of the tree's selected node when
// from_tree): one malloc'd block holding n pointers then the strings, to be
// freed with free(). NULL with n 0 when nothing is selected (or on ENOMEM:
// then errno is set).
char **fv_targets(fview *v, bool from_tree, int *n);
// "N items", "N selected" or "name  12.3 KB".
void fv_status(fview *v, char *out, size_t size);
void fv_free(fview *v);

#endif
