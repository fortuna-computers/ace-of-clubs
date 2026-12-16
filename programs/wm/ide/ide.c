// ide: a programming IDE for Lua (task 9.5). `ide <folder>` opens the folder
// as a project: its tree on the left, the open files in code-editor tabs on
// the right, a toolbar, menus and a status bar. This file holds the window,
// menus, toolbar, status bar, layout, find and go to; ide_tree.c the tree,
// ide_tabs.c the tabs, ide_proj.c the projects, ide_run.c Run and the output pane.
// ide_conf.c holds the settings, ide_settings.c their dialog, ide_git.c the Git menu.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ace/config.h>

#include "ide.h"

#define TB_H_FULL 26     // the toolbar row
#define BTN_W 72
#define BTN_COMMIT_W 112   // "⇡ Commit+Push"
#define STATUS_H_FULL 16

#define TB_H (app.conf.toolbar ? TB_H_FULL : 0)
#define STATUS_H (app.conf.statusbar ? STATUS_H_FULL : 0)

ide_app app;

enum {
    M_NEW_FILE = 1, M_SAVE, M_SAVE_ALL, M_CLOSE_TAB, M_EXIT,
    M_UNDO, M_REDO, M_CUT, M_COPY, M_PASTE, M_SELECT_ALL,
    M_FIND, M_FIND_NEXT, M_REPLACE, M_GOTO, M_COMMENT,
    M_SETTINGS, M_REFRESH, M_PREV_TAB, M_NEXT_TAB,
    M_NEW_PROJECT, M_OPEN_PROJECT, M_CLOSE_PROJECT, M_OPEN_EDITOR,
    M_PLAY, M_STOP, M_GOTO_ERROR, M_OUTPUT, M_GOTO_DEF, M_CHECK, M_BUILD,
    M_GIT_COMMIT, M_GIT_PULL, M_GIT_STATUS,
    M_ABOUT,
    M_RECENT0 = 100,   // M_RECENT0 + i: the i-th recent project
};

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

const ide_recent_ops ide_cfg_ops = { cfg_get, cfg_set, NULL };

bool ide_conf_commit(const ide_conf *next)
{
    const char *failed = NULL;
    if (ide_conf_save(next, &app.conf, &ide_cfg_ops, &failed) != 0) {
        int err = errno;
        fprintf(stderr, "ide: can't save [ide] %s: %s\n", failed, strerror(err));
        // The keys before the failed one are already written: put the old values back, so the
        // file and app.conf agree (best effort; a second failure is not reported again).
        const char *ignored;
        ide_conf_save(&app.conf, next, &ide_cfg_ops, &ignored);
        return false;
    }
    app.conf = *next;
    return true;
}

static long menu_state = -1;   // what the sent menu was made for (see update_menu)

void ide_menu_changed(void)
{
    app.menu_gen++;
}

void ide_error(const char *what, const char *path, int err)
{
    char t[IDE_PATH_MAX + 160];
    if (err == ENOTEMPTY)
        snprintf(t, sizeof t, "Can't %s %s: Folder not empty", what, path);
    else
        snprintf(t, sizeof t, "Can't %s %s: %s", what, path, strerror(err));
    fprintf(stderr, "ide: %s\n", t);
    ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_ERROR);
}

// ---- Menu, status bar ----------------------------------------------------------------

static void update_menu(void)
{
    ide_file *cur = ide_tab_current();
    bool any = cur != NULL, editor = any && cur->view == IDE_VIEW_EDITOR, md = any && cur->view == IDE_VIEW_MD;
    bool running = ide_run_running(), has_error = ide_run_error() != NULL, can_def = ide_def_can_goto();
    long state = (any ? 1 : 0) | (editor ? 2 : 0) | (md ? 4 : 0) | (app.open ? 8 : 0)
                 | (running ? 16 : 0) | (has_error ? 32 : 0) | (app.git ? 64 : 0) | (can_def ? 128 : 0) | ((long)app.menu_gen << 8);
    if (state == menu_state)
        return;
    menu_state = state;
    const unsigned C = WM_MOD_CTRL, S = WM_MOD_SHIFT, A = WM_MOD_ALT;
    const uint8_t OFF = WM_MENU_DISABLED, SEP = WM_MENU_SEPARATOR;
    const uint8_t T = editor ? 0 : OFF, TA = any ? 0 : OFF, TP = app.open ? 0 : OFF;
    const uint8_t G = app.open && app.git ? 0 : OFF;
    wm_menu_item items[72];
    size_t n = 0;
    char recent[IDE_RECENT_MAX][WM_MENU_LABEL_MAX + 1];
#define ITEM(depth, flags, id, mods, key, label) \
    items[n++] = (wm_menu_item){ depth, flags, id, mods, key, label }
    ITEM(0, 0, 0, 0, 0, "File");
    ITEM(1, TP, M_NEW_FILE, C, 'n', "New File...");
    ITEM(1, T, M_SAVE, C, 's', "Save");
    ITEM(1, TA, M_SAVE_ALL, C | S, 's', "Save All");
    ITEM(1, TA, M_CLOSE_TAB, C, 'w', "Close Tab");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, 0, M_EXIT, 0, 0, "Exit");
    ITEM(0, 0, 0, 0, 0, "Edit");
    ITEM(1, md ? 0 : OFF, M_OPEN_EDITOR, 0, 0, "Open in Editor");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, T, M_UNDO, C, 'z', "Undo");
    ITEM(1, T, M_REDO, C, 'y', "Redo");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, T, M_CUT, C, 'x', "Cut");
    ITEM(1, T, M_COPY, C, 'c', "Copy");
    ITEM(1, T, M_PASTE, C, 'v', "Paste");
    ITEM(1, T, M_SELECT_ALL, C, 'a', "Select All");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, T, M_FIND, C, 'f', "Find...");
    ITEM(1, T, M_FIND_NEXT, 0, WM_KEY_HID(0x3C), "Find Next");
    ITEM(1, T, M_REPLACE, C, 'h', "Replace...");
    ITEM(1, T, M_GOTO, C, 'g', "Go to Line...");
    ITEM(1, can_def ? 0 : OFF, M_GOTO_DEF, 0, WM_KEY_HID(0x45), "Go to Definition");
    ITEM(1, T, M_COMMENT, C, '/', "Toggle Comment");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, 0, M_SETTINGS, 0, 0, "Settings...");
    ITEM(0, 0, 0, 0, 0, "View");
    ITEM(1, TP, M_REFRESH, 0, 0, "Refresh Tree");
    ITEM(1, TA, M_PREV_TAB, A, ',', "Previous Tab");
    ITEM(1, TA, M_NEXT_TAB, A, '.', "Next Tab");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, TP, M_OUTPUT, C, 'j', "Output");
    ITEM(0, 0, 0, 0, 0, "Project");
    ITEM(1, 0, M_NEW_PROJECT, 0, 0, "New Project...");
    ITEM(1, 0, M_OPEN_PROJECT, 0, 0, "Open Project...");
    ITEM(1, app.recent.n > 0 ? 0 : OFF, 0, 0, 0, "Recent");
    for (int i = 0; i < app.recent.n; i++) {   // as a submenu: "1 /sd/foo", a long path cut at its start
        const char *p = app.recent.path[i];
        size_t len = strlen(p), room = WM_MENU_LABEL_MAX - 2;
        if (len > room) {
            p += len - (room - 3);
            while (((unsigned char)*p & 0xC0) == 0x80)
                p++;
            snprintf(recent[i], sizeof recent[i], "%d ...%s", i + 1, p);
        } else {
            snprintf(recent[i], sizeof recent[i], "%d %s", i + 1, p);
        }
        ITEM(2, 0, M_RECENT0 + i, 0, 0, recent[i]);
    }
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, TP, M_CLOSE_PROJECT, 0, 0, "Close Project");
    ITEM(0, 0, 0, 0, 0, "Run");
    ITEM(1, TP, M_PLAY, 0, WM_KEY_HID(0x3E), "Run");
    ITEM(1, running ? 0 : OFF, M_STOP, S, WM_KEY_HID(0x3E), "Stop");
    ITEM(1, has_error ? 0 : OFF, M_GOTO_ERROR, 0, WM_KEY_HID(0x3D), "Go to Error");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, app.open && !running ? 0 : OFF, M_CHECK, C, WM_KEY_HID(0x40), "Check");   // Ctrl+F7
    ITEM(1, app.open && !running ? 0 : OFF, M_BUILD, 0, 0, "Build to Lua");
    ITEM(0, 0, 0, 0, 0, "Git");
    ITEM(1, G, M_GIT_COMMIT, C | S, 'k', "Commit + Push...");
    ITEM(1, G, M_GIT_PULL, C | S, 'l', "Pull");
    ITEM(1, SEP, 0, 0, 0, "");
    ITEM(1, G, M_GIT_STATUS, 0, 0, "Status");
    ITEM(0, 0, 0, 0, 0, "Help");
    ITEM(1, 0, M_ABOUT, 0, 0, "About");
#undef ITEM
    ui_window_set_menu(app.win, items, n);
}

static const char *kind_name(ide_kind k)
{
    switch (k) {
    case IDE_KIND_LUA: return "Lua";
    case IDE_KIND_TEAL: return "Teal";
    case IDE_KIND_C: return "C";
    case IDE_KIND_MARKDOWN: return "Markdown";
    default: return "Text";
    }
}

static void update_status(void)
{
    ide_file *f = ide_tab_current();
    char t[160] = "";
    if (f != NULL && f->view == IDE_VIEW_HEX) {
        size_t a = 0, b = 0;
        ui_hex_selection(f->page, &a, &b);
        snprintf(t, sizeof t, "Offset 0x%zX | Binary (read-only)", b);
    } else if (f != NULL && f->view == IDE_VIEW_MD) {
        snprintf(t, sizeof t, "Markdown (viewer)");
    } else if (f != NULL) {
        ui_code_pos p = { 0, 0 };
        ui_code_cursor(f->page, &p);
        size_t len;
        const char *line = ui_code_line(f->page, p.line, &len);
        int col = 1;   // in characters: count the UTF-8 lead bytes before the cursor
        for (int i = 0; line != NULL && i < p.col && (size_t)i < len; i++)
            col += ((unsigned char)line[i] & 0xC0) != 0x80;
        snprintf(t, sizeof t, "Ln %d, Col %d | %s%s", p.line + 1, col, kind_name(f->kind),
                 ui_code_modified(f->page) ? " | Modified" : "");
        ui_code_vi_info vi;
        if (ui_code_vi(f->page) && ui_code_vi_status(f->page, &vi) == 0) {
            static const char *const mode[] = { "NORMAL", "INSERT", "REPLACE", "VISUAL", "V-LINE", "PENDING", "" };
            size_t len = strlen(t);
            snprintf(t + len, sizeof t - len, " | %s %s", mode[vi.mode], vi.mode == UI_CODE_VI_CMDLINE ? vi.cmdline : vi.message);
        }
    }
    const char *err = ide_run_error();
    if (err != NULL) {
        size_t len = strlen(t);
        snprintf(t + len, sizeof t - len, "%s%s", len > 0 ? " | " : "", err);
    }
    const char *def = ide_def_status();
    if (def != NULL) {
        size_t len = strlen(t);
        snprintf(t + len, sizeof t - len, "%s%s", len > 0 ? " | " : "", def);
    }
    if (strcmp(t, ui_widget_text(app.status)) != 0)
        ui_widget_set_text(app.status, t);
}

void ide_refresh(void)
{
    ui_widget_enable(app.b_save, ide_tab_editor() != NULL);
    ui_widget_enable(app.b_new, app.open);
    // The run buttons are there with a project only (and with the toolbar).
    ui_widget_show(app.b_play, app.open && app.conf.toolbar);
    ui_widget_show(app.b_stop, app.open && app.conf.toolbar);
    ui_widget_enable(app.b_stop, ide_run_running());
    ui_widget_enable(app.b_commit, app.open && app.git);
    ui_widget_enable(app.b_pull, app.open && app.git);
    update_status();
    update_menu();
}

// ---- Layout -------------------------------------------------------------------------

// Which pane of the main split holds the tree (fixed at start: the widgets can't change parent).
static int tree_pane(void)
{
    return app.conf.tree_right ? 1 : 0;
}

static void layout_panes(void)
{
    int w, h;
    ui_widget_rect(ui_split_pane(app.split, tree_pane()), NULL, NULL, &w, &h);
    ui_widget_move(app.tree, 0, 0, w, h);
    static bool busy;   // moving rsplit makes it report its own layout
    if (busy)
        return;
    busy = true;
    ui_widget_rect(ui_split_pane(app.split, 1 - tree_pane()), NULL, NULL, &w, &h);
    ui_widget_move(app.rsplit, 0, 0, w, h);
    ui_widget_rect(app.content, NULL, NULL, &w, &h);
    ide_tabs_layout(w, h);
    ide_proj_layout(w, h);
    ui_widget_rect(ui_split_pane(app.rsplit, 1), NULL, NULL, &w, &h);
    ide_run_layout(w, h);
    busy = false;
}

static void layout(int w, int h)
{
    int sh = h - TB_H - STATUS_H;
    ui_widget_move(app.split, 0, TB_H, w, sh > 32 ? sh : 32);   // UI_SPLIT_LAYOUT follows
    ui_widget_move(app.status, 4, h - STATUS_H_FULL + 2, w - 8 > 1 ? w - 8 : 1, STATUS_H_FULL - 4);
}

void ide_relayout(void)
{
    int w, h;
    ui_widget_rect(app.win, NULL, NULL, &w, &h);
    layout(w, h);
    layout_panes();
}

// app.conf changed: the open editors, then what the window shows.
void ide_conf_apply(void)
{
    ide_tabs_apply_conf();
    ui_widget *tb[] = { app.b_new, app.b_save };   // Run and Stop: ide_refresh
    for (size_t i = 0; i < sizeof tb / sizeof *tb; i++)
        ui_widget_show(tb[i], app.conf.toolbar);
    ui_widget_show(app.status, app.conf.statusbar);
    ide_relayout();
    ide_git_check();   // the Git buttons follow the toolbar setting too; refreshes
}

// ---- Find, replace, go to -------------------------------------------------------------

static unsigned code_flags(unsigned f)
{
    return (f & UI_FIND_CASE ? 0 : UI_CODE_ICASE) | (f & UI_FIND_WORD ? UI_CODE_WORD : 0)
         | (f & UI_FIND_UP ? UI_CODE_BACKWARD : 0);
}

static void not_found(ui_window *owner, const char *what)
{
    char t[UI_FIND_TEXT_MAX + 32];
    snprintf(t, sizeof t, "Cannot find \"%s\"", what);
    ui_message_box_run(owner, "IDE", t, UI_MB_OK | UI_MB_INFO);
}

// Carry out one find request on the current editor; boxes go over owner.
static void do_find(ui_window *owner, const ui_find_req *r)
{
    ide_file *f = ide_tab_editor();
    if (f == NULL)
        return;
    // The editor remembers its last needle: find again only for the same search.
    bool same = f->searched && app.have_last && strcmp(app.last.what, r->what) == 0
                && app.last.flags == r->flags;
    app.last = *r;
    app.have_last = true;
    int found;
    switch (r->action) {
    case UI_FIND_NEXT:
        found = same ? ui_code_find_again(f->page, r->flags & UI_FIND_UP)
                     : ui_code_find(f->page, r->what, code_flags(r->flags));
        f->searched = true;
        if (found <= 0)
            not_found(owner, r->what);
        break;
    case UI_FIND_REPLACE_ONE:
        // The first press finds; later ones replace the match and find the next.
        found = same ? ui_code_replace(f->page, r->with)
                     : ui_code_find(f->page, r->what, code_flags(r->flags));
        f->searched = true;
        ide_tab_sync(f);
        if (found <= 0)
            not_found(owner, r->what);
        break;
    case UI_FIND_REPLACE_ALL: {
        int n = ui_code_replace_all(f->page, r->what, r->with, code_flags(r->flags));
        ide_tab_sync(f);
        if (n <= 0) {
            not_found(owner, r->what);
        } else {
            char t[48];
            snprintf(t, sizeof t, "Replaced %d occurrence%s", n, n == 1 ? "" : "s");
            ui_message_box_run(owner, "IDE", t, UI_MB_OK | UI_MB_INFO);
        }
        break;
    }
    }
    ide_refresh();
}

static void on_find(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    if (event == UI_FIND)   // not UI_DIALOG_DONE: its arg is the result code
        do_find((ui_window *)w, arg);
}

void ide_find_open(bool replace)
{
    ide_file *f = ide_tab_editor();
    if (f == NULL)
        return;
    ui_find_req req;
    if (app.have_last)
        req = app.last;
    else
        memset(&req, 0, sizeof req);
    req.action = UI_FIND_NEXT;
    if (replace)
        req.flags &= ~(unsigned)UI_FIND_UP;
    // A short one-line selection is what the user wants to look for.
    ui_code_pos a, b;
    size_t len;
    if (ui_code_selection(f->page, &a, &b) == 0 && a.line == b.line && b.col > a.col
        && b.col - a.col < UI_FIND_TEXT_MAX) {
        const char *line = ui_code_line(f->page, a.line, &len);
        if (line != NULL && (size_t)b.col <= len) {
            memcpy(req.what, line + a.col, (size_t)(b.col - a.col));
            req.what[b.col - a.col] = '\0';
        }
    }
    ui_find_dialog_run(app.win, replace, &req, on_find, NULL);
    ui_widget_focus(f->page);
}

static void find_next(void)
{
    if (!app.have_last) {
        ide_find_open(false);
        return;
    }
    ui_find_req r = app.last;
    r.action = UI_FIND_NEXT;
    do_find(app.win, &r);
}

static void go_to_line(void)
{
    ide_file *f = ide_tab_editor();
    if (f == NULL)
        return;
    ui_code_pos p;
    ui_code_cursor(f->page, &p);
    int max = ui_code_line_count(f->page);
    char init[16], buf[16], prompt[40];
    snprintf(init, sizeof init, "%d", p.line + 1);
    snprintf(prompt, sizeof prompt, "Line number (1-%d):", max);
    for (;;) {
        if (ui_input_box_run(app.win, "Go to Line", prompt, init, 0, buf, sizeof buf) != UI_ID_OK)
            break;
        char *end;
        long n = strtol(buf, &end, 10);
        if (end != buf && *end == '\0' && n >= 1 && n <= max) {
            ui_code_set_cursor(f->page, (ui_code_pos){ (int)n - 1, 0 });
            break;
        }
        ui_message_box_run(app.win, "IDE", "The line number is beyond the total number of lines",
                           UI_MB_OK | UI_MB_INFO);
        snprintf(init, sizeof init, "%s", buf);
    }
    ui_widget_focus(f->page);
    ide_refresh();
}

// ---- Commands -------------------------------------------------------------------------

static void remember_size(void)
{
    ide_conf next = app.conf;
    ui_widget_rect(app.win, NULL, NULL, &next.width, &next.height);
    ide_conf_commit(&next);   // a failure is on stderr
}

static void quit(void)
{
    if (!ide_proj_close())
        return;
    remember_size();
    ui_widget_destroy(app.win);
    ui_quit();
}

static void edit(ui_edit_cmd cmd)
{
    ide_file *f = ide_tab_editor();
    if (f == NULL)
        return;
    ui_widget_edit(f->page, cmd);
    ide_tab_sync(f);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    ide_file *f = ide_tab_current();
    switch (*(int *)arg) {
    case M_NEW_FILE: ide_tree_new_file(); break;
    case M_SAVE: if (f != NULL) ide_tab_save(f); break;
    case M_SAVE_ALL: ide_tab_save_all(); break;
    case M_CLOSE_TAB: if (f != NULL) ide_tab_close(ui_tabs_selected(app.tabs)); break;
    case M_EXIT: quit(); break;
    case M_UNDO: edit(UI_EDIT_UNDO); break;
    case M_REDO: edit(UI_EDIT_REDO); break;
    case M_CUT: edit(UI_EDIT_CUT); break;
    case M_COPY: edit(UI_EDIT_COPY); break;
    case M_PASTE: edit(UI_EDIT_PASTE); break;
    case M_SELECT_ALL: edit(UI_EDIT_SELECT_ALL); break;
    case M_FIND: ide_find_open(false); break;
    case M_FIND_NEXT: find_next(); break;
    case M_REPLACE: ide_find_open(true); break;
    case M_GOTO: go_to_line(); break;
    case M_GOTO_DEF: ide_def_goto_cursor(); break;
    case M_COMMENT: {
        ide_file *e = ide_tab_editor();
        if (e != NULL) {
            ui_code_toggle_comment(e->page);
            ide_tab_sync(e);
        }
        break;
    }
    case M_OPEN_EDITOR:
        if (f != NULL && f->view == IDE_VIEW_MD)
            ide_tab_open_as(f->path, IDE_VIEW_EDITOR);
        break;
    case M_NEW_PROJECT: ide_proj_new(); break;
    case M_OPEN_PROJECT: ide_proj_pick(); break;
    case M_CLOSE_PROJECT: ide_proj_close(); break;
    case M_SETTINGS: ide_settings_run(); break;
    case M_REFRESH: ide_tree_refresh(); break;
    case M_PREV_TAB: ide_tab_step(-1); break;
    case M_NEXT_TAB: ide_tab_step(1); break;
    case M_PLAY: ide_run_play(); break;
    case M_CHECK: ide_run_check(); break;
    case M_BUILD: ide_run_build(); break;
    case M_STOP: ide_run_stop(); break;
    case M_GOTO_ERROR: ide_run_goto_error(); break;
    case M_OUTPUT: ide_run_toggle_output(); break;
    case M_GIT_COMMIT: ide_git_commit_push(); break;
    case M_GIT_PULL: ide_git_pull(); break;
    case M_GIT_STATUS: ide_git_status(); break;
    case M_ABOUT:
        ui_message_box_run(app.win, "About", "IDE\nA Lua IDE for the Ace of Clubs", UI_MB_OK | UI_MB_INFO);
        break;
    default:
        if (*(int *)arg >= M_RECENT0 && *(int *)arg < M_RECENT0 + IDE_RECENT_MAX)
            ide_proj_open_recent(*(int *)arg - M_RECENT0);
        break;
    }
}

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    ide_file *f = ide_tab_current();
    if (w == app.b_new)
        ide_tree_new_file();
    else if (w == app.b_save && f != NULL && f->view == IDE_VIEW_EDITOR)
        ide_tab_save(f);
    else if (w == app.b_play)
        ide_run_play();
    else if (w == app.b_stop)
        ide_run_stop();
    else if (w == app.b_commit)
        ide_git_commit_push();
    else if (w == app.b_pull)
        ide_git_pull();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    quit();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void on_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    layout_panes();
}

static void on_tree_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_conf next = app.conf;   // UI_CHANGED: a drag ended with a new width
    next.tree_width = ui_split_size(app.split);
    ide_conf_commit(&next);
}

static void on_output_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_run_output_changed();   // UI_CHANGED: a drag ended with a new height
}

// ---- Start ----------------------------------------------------------------------------

static int make_window(void)
{
    int w = app.conf.width, h = app.conf.height, tp = tree_pane(), tw = app.conf.tree_width;
    app.win = ui_window_new("IDE", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return -1;
    app.b_new = ui_button_new(app.win, 4, 2, BTN_W, TB_H_FULL - 4, "New File");
    app.b_save = ui_button_new(app.win, 4 + (BTN_W + 4), 2, BTN_W, TB_H_FULL - 4, "Save");
    app.b_play = ui_button_new(app.win, 4 + 2 * (BTN_W + 4) + 8, 2, BTN_W, TB_H_FULL - 4, "Run");
    app.b_stop = ui_button_new(app.win, 4 + 3 * (BTN_W + 4) + 8, 2, BTN_W, TB_H_FULL - 4, "Stop");
    int gx = 4 + 4 * (BTN_W + 4) + 16;
    app.b_commit = ui_button_new(app.win, gx, 2, BTN_COMMIT_W, TB_H_FULL - 4, "\xe2\x87\xa1 Commit+Push");
    app.b_pull = ui_button_new(app.win, gx + BTN_COMMIT_W + 4, 2, BTN_W, TB_H_FULL - 4, "\xe2\x87\xa3 Pull");
    app.split = ui_split_new(app.win, 0, TB_H, w, h - TB_H - STATUS_H, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.win, 4, h - STATUS_H_FULL + 2, w - 8, STATUS_H_FULL - 4, "");
    if (app.b_new == NULL || app.b_save == NULL || app.b_play == NULL || app.b_stop == NULL
        || app.b_commit == NULL || app.b_pull == NULL || app.split == NULL || app.status == NULL)
        return -1;
    app.tree = ui_tree_new(ui_split_pane(app.split, tp), 0, 0, tw, 100);
    app.rsplit = ui_split_new(ui_split_pane(app.split, 1 - tp), 0, 0, w - tw, h - TB_H - STATUS_H,
                              UI_SPLIT_TOP_BOTTOM);
    if (app.rsplit == NULL)
        return -1;
    app.content = ui_split_pane(app.rsplit, 0);
    app.tabs = ui_tabs_new(app.content, 0, 0, 0);
    if (app.tree == NULL || app.tabs == NULL)
        return -1;
    ui_widget_show(app.b_play, false);   // ide_refresh shows them with a project
    ui_widget_show(app.b_stop, false);
    ui_split_set_fixed(app.rsplit, 1);
    ui_split_set_min(app.rsplit, 48, 48);
    ui_split_set_size(app.rsplit, app.conf.output_height);
    ui_on(app.rsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.rsplit, UI_CHANGED, on_output_split, NULL);
    ui_on(app.b_play, UI_CLICKED, on_button, NULL);
    ui_on(app.b_stop, UI_CLICKED, on_button, NULL);
    ui_on(app.b_commit, UI_CLICKED, on_button, NULL);
    ui_on(app.b_pull, UI_CLICKED, on_button, NULL);
    ui_widget_show(app.b_commit, false);   // ide_git_check shows them in a Git project
    ui_widget_show(app.b_pull, false);
    ui_split_set_fixed(app.split, tp);
    ui_split_set_min(app.split, tp == 0 ? 80 : 120, tp == 0 ? 120 : 80);
    ui_split_set_size(app.split, tw);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.split, UI_CHANGED, on_tree_split, NULL);
    ui_on(app.b_new, UI_CLICKED, on_button, NULL);
    ui_on(app.b_save, UI_CLICKED, on_button, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    if (!app.conf.toolbar || !app.conf.statusbar) {
        ui_widget *tb[] = { app.b_new, app.b_save };   // Run and Stop: ide_refresh
        for (size_t i = 0; i < sizeof tb / sizeof *tb; i++)
            ui_widget_show(tb[i], app.conf.toolbar);
        ui_widget_show(app.status, app.conf.statusbar);
        layout(w, h);
    }
    ide_tabs_init();
    ide_proj_init();
    ide_run_init();
    layout_panes();
    return ide_tree_init();
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: ide [folder]\n");
        return 2;
    }
    char folder[IDE_PATH_MAX];
    if (argc == 2 && ide_proj_resolve(argv[1], folder, sizeof folder) != 0) {
        fprintf(stderr, "ide: %s: %s\n", argv[1], strerror(errno));
        return 1;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "ide: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    ide_conf_load(&app.conf, &ide_cfg_ops);
    if (make_window() != 0) {
        fprintf(stderr, "ide: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ide_proj_start(argc == 2 ? folder : NULL);
    int status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
