// ide.h -- the IDE window (task 9.5e2): the shared state and what ide.c,
// ide_tree.c and ide_tabs.c call each other. One window, one project folder.
#ifndef IDE_H
#define IDE_H
#include <stdbool.h>
#include <stddef.h>

#include "ui.h"
#include "ui_code.h"
#include "ide_kind.h"

#define IDE_PATH_MAX 256

// An open file: one tab, one page widget. The tab's data points to it.
typedef struct {
    char path[IDE_PATH_MAX];   // absolute
    ide_kind kind;
    ui_widget *page;           // the code editor
    bool searched;             // a ui_code_find ran on this page (find_again works)
} ide_file;

typedef struct {
    ui_window *win;
    ui_widget *split, *tree, *tabs, *status;
    ui_widget *b_new, *b_save, *b_play, *b_stop;
    char root[IDE_PATH_MAX];   // the project folder, absolute, no trailing '/'
    char name[64];             // its last component (the tree's root node, the title)
    ui_find_req last;          // the last find request, for F3 and other tabs
    bool have_last;
} ide_app;

extern ide_app app;

// ide.c
void ide_error(const char *what, const char *path, int err);   // "Can't <what> <path>: <err>"
void ide_refresh(void);                 // status bar and menu after a change
void ide_find_open(bool replace);       // the find or replace dialog on the current editor

// ide_tree.c
int ide_tree_init(void);                // the root node, open; -1 on failure (logged)
void ide_tree_refresh(void);            // re-read the open folders, keep expansion and selection
void ide_tree_new_file(void);           // New File in the selected folder (asks the name)

// ide_tabs.c
void ide_tabs_init(void);               // app.tabs made: its callbacks
void ide_tabs_layout(int w, int h);     // pane 1's size: the strip and the pages
void ide_tab_open(const char *path);    // open (or select) a file in a tab
ide_file *ide_tab_current(void);        // NULL: no tab
bool ide_tab_save(ide_file *f);         // false: failed (a box said why)
bool ide_tab_save_all(void);
bool ide_tab_close(int index);          // asks when modified; false: cancelled or failed
bool ide_tab_close_all(void);           // false: the user cancelled
void ide_tab_step(int delta);           // previous / next, wrapping
void ide_tab_sync(ide_file *f);         // the tab's dot and the status from the editor
void ide_tab_renamed(const char *from, const char *to);   // a file or folder moved
void ide_tab_deleted(const char *path);  // a file was deleted: close its tab, no question

#endif
