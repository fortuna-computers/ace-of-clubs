// ide.h -- the IDE window (task 9.5e2): the shared state and what ide.c,
// ide_tree.c and ide_tabs.c call each other. One window, one project folder.
#ifndef IDE_H
#define IDE_H
#include <stdbool.h>
#include <stddef.h>
#include <spawn.h>
#include <sys/types.h>
#include <time.h>

#include "ui.h"
#include "ui_code.h"
#include "ide_conf.h"
#include "ide_kind.h"
#include "ide_util.h"      // IDE_PATH_MAX
#include "ide_recent.h"
#include "ide_seq.h"

#define IDE_TL "/sys/sh/tl"                     // the Teal compiler (Check)
#define IDE_TL_FILES_MAX (IDE_SEQ_ARGS - 2)     // .tl files in one Check: argv has tl and the verb

// What a tab shows: the page widget's type. A path may have two tabs, an editor and a viewer.
typedef enum { IDE_VIEW_EDITOR, IDE_VIEW_MD, IDE_VIEW_HEX } ide_view;

// An open file: one tab, one page widget. The tab's data points to it.
typedef struct {
    char path[IDE_PATH_MAX];   // absolute
    ide_kind kind;
    ide_view view;
    ui_widget *page;           // ui_code, ui_md or ui_hex by view
    bool searched;             // a ui_code_find ran on this page (find_again works)
    time_t mtime;              // the file's, at load or save (a Git pull reloads changed tabs)
    off_t size;
} ide_file;

typedef struct {
    ui_window *win;
    ui_widget *split, *tree, *tabs, *status;
    ui_widget *rsplit, *content, *out;   // the right pane's split: content (tabs, start pane) over the output term
    ui_widget *b_new, *b_save, *b_play, *b_stop, *b_commit, *b_pull;
    bool git;                  // the project folder has a .git folder (ide_git_check)
    bool open;                 // a project is open (else the start pane shows)
    char root[IDE_PATH_MAX];   // the project folder, absolute, no trailing '/'
    char name[64];             // its last component (the tree's root node, the title)
    ide_conf conf;             // the [ide] settings (ide_conf_commit changes them)
    ide_recent recent;         // the last projects, newest first
    unsigned menu_gen;         // bumped when the menu's content changes (the recent list)
    ui_widget *start_label, *start_list, *start_new, *start_open;   // the start pane
    ui_find_req last;          // the last find request, for F3 and other tabs
    bool have_last;
} ide_app;

extern ide_app app;

// ide.c
void ide_error(const char *what, const char *path, int err);   // "Can't <what> <path>: <err>"
void ide_refresh(void);                 // status bar and menu after a change
void ide_find_open(bool replace);       // the find or replace dialog on the current editor
void ide_menu_changed(void);            // rebuild the menu on the next ide_refresh
extern const ide_recent_ops ide_cfg_ops;   // [ide] key = value through ace_config
bool ide_conf_commit(const ide_conf *next);   // write what changed, then app.conf = *next; false: a write failed (stderr; the keys already written are put back)
void ide_conf_apply(void);              // after a change of app.conf: tabs, toolbar, status bar, layout
void ide_relayout(void);                // place the panes again (a font changed)
void ide_settings_run(void);            // Edit > Settings... (ide_settings.c)

// ide_run.c (Play, Stop, the output pane)
void ide_run_init(void);                // the output terminal in the right split's pane 1; hidden
void ide_run_layout(int w, int h);      // the output pane's size
void ide_run_play(void);                // Run > Play: main.lua, else main.tl (asks to restart when running)
void ide_run_check(void);               // Run > Check: tl check on the project's .tl files (with .d.tl)
void ide_run_build(void);               // Run > Build to Lua: tl gen on them (no .d.tl), then the tree refreshed
void ide_run_stop(void);                // Run > Stop (the end is reported later, by the loop)
void ide_run_stop_now(void);            // stop and wait (closing the project or the IDE)
bool ide_run_running(void);
const char *ide_run_error(void);        // "Error: main.lua:3" after a failed Play, Check or Build, else NULL
void ide_run_goto_error(void);          // open the file at the error's line (and column, when given)
void ide_run_toggle_output(void);       // View > Output
void ide_run_output_changed(void);      // the user dragged the bar: save the height
// true: nothing runs. Else false, after asking question (Yes / No) unless a stop is already
// under way; on Yes the program is stopped and again() is called when it has ended.
bool ide_run_free(const char *question, void (*again)(void));
// Start seq's commands in the output pane (its strings move to the run; seq is left empty).
// on_end (may be NULL) is called when the run ends, with the last exit code, -1 when it was
// stopped or a command couldn't start. false: nothing started (a box said why).
bool ide_run_start(ide_seq *seq, void (*on_end)(int code));
// posix_spawn of argv[0] in the project folder, with fa; own_group: in a new process group.
// The pid, or -1 and errno.
pid_t ide_spawn(char *const argv[], const posix_spawn_file_actions_t *fa, bool own_group);
// As ide_spawn, with the child's environment envp.
pid_t ide_spawn_env(char *const argv[], const posix_spawn_file_actions_t *fa, bool own_group,
                    char *const envp[]);

// ide_git.c (Git menu, 14.24e)
void ide_git_check(void);               // app.git from the folder; the Git buttons shown or hidden
void ide_git_commit_push(void);         // save all, check, ask the message, add + commit + push
void ide_git_pull(void);                // save all, pull, then refresh, reload, open conflicts
void ide_git_status(void);              // git status in the output pane

// ide_tree.c
int ide_tree_init(void);                // the tree's callbacks; -1 on failure (logged)
int ide_tree_open_root(void);           // the root node for app.root, open; -1 on failure
void ide_tree_close_root(void);         // drop every node
void ide_tree_refresh(void);            // re-read the open folders, keep expansion and selection
void ide_tree_new_file(void);           // New File in the selected folder (asks the name)

// ide_tabs.c
void ide_tabs_init(void);               // app.tabs made: its callbacks
void ide_tabs_layout(int w, int h);     // pane 1's size: the strip and the pages
void ide_tab_open(const char *path);    // open (or select) a file in a tab; Markdown by [ide] md_open
void ide_tab_open_quiet(const char *path);   // the same, never asking (Markdown: the editor unless md_open = viewer)
void ide_tab_open_as(const char *path, ide_view view);   // a Markdown file in this view
ide_file *ide_tab_current(void);        // NULL: no tab
ide_file *ide_tab_editor(void);         // the current tab if it is a code editor, else NULL
int ide_tab_count(void);
ide_file *ide_tab_at(int index);
int ide_tab_selected(void);             // -1: none
void ide_tabs_apply_conf(void);        // app.conf's editor settings on every open code editor
void ide_tab_drop_all(void);            // close every tab without asking
bool ide_tab_save(ide_file *f);         // false: failed (a box said why)
bool ide_tab_save_all(void);
bool ide_tab_close(int index);          // asks when modified; false: cancelled or failed
bool ide_tab_close_all(void);           // false: the user cancelled
void ide_tab_step(int delta);           // previous / next, wrapping
void ide_tab_sync(ide_file *f);         // the tab's dot and the status from the editor
void ide_tab_renamed(const char *from, const char *to);   // a file or folder moved
void ide_tab_deleted(const char *path);  // a file was deleted: close its tab, no question
void ide_tabs_reload_changed(void);     // reload the tabs whose file's mtime or size changed

// ide_def.c (Go to Definition, 5.4g3)
bool ide_def_can_goto(void);            // the current tab is a Lua or Teal editor
void ide_def_goto(ide_file *f, ui_code_pos pos);   // open the definition of the name at pos in f's editor
void ide_def_goto_cursor(void);         // the same at the current editor's cursor (F12, the menu)
void ide_def_invalidate(void);          // a file changed (save, reload, rename, delete): drop the cached answers
void ide_def_reset(void);               // the project closes: stop the helper, drop everything
const char *ide_def_status(void);       // "Indexing..." or "No definition found for x", else NULL

// ide_proj.c
int ide_proj_resolve(const char *arg, char *out, size_t size);   // arg as an absolute folder; -1 errno
void ide_proj_init(void);               // the start pane's widgets and callbacks
void ide_proj_layout(int w, int h);     // the start pane in pane 1's size
void ide_proj_start(const char *folder);   // at start: the folder, else the reopen setting, else the start pane
bool ide_proj_open(const char *folder); // closes the current project first; false: not opened (a box said why)
bool ide_proj_close(void);              // false: the user cancelled
void ide_proj_new(void);                // New Project...: folder, name, files
void ide_proj_pick(void);               // Open Project...: the folder dialog
void ide_proj_open_recent(int i);       // the recent list's i-th entry

#endif
