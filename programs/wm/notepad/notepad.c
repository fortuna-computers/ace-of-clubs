// notepad: a plain-text editor after Windows' Notepad (task 9.4d3). One text
// area, File / Edit / Format / View / Help menus and a status bar. np_text.c
// and np_file.c hold what doesn't need the widgets; this file wires them.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wm_client.h>

#include "ui.h"
#include "np_file.h"
#include "np_text.h"

#define FILTER "Text files|*.txt|All files|*"
#define STATUS_H (12 + 4)

enum {
    M_NEW = 1, M_OPEN, M_SAVE, M_SAVE_AS, M_EXIT,
    M_UNDO, M_REDO, M_CUT, M_COPY, M_PASTE, M_DELETE,
    M_FIND, M_FIND_NEXT, M_FIND_PREV, M_REPLACE, M_GOTO, M_SELECT_ALL, M_TIMEDATE,
    M_WRAP, M_FONT, M_STATUS, M_ABOUT,
};

// What the menu was last sent for: bits.
enum { MS_UNDO = 1, MS_REDO = 2, MS_CUT = 4, MS_COPY = 8, MS_WRAP = 16, MS_STATUS = 32 };

static struct {
    ui_window *win;
    ui_widget *area, *status;
    char path[256];            // "" = Untitled
    bool crlf;
    bool modified;
    bool wrap, show_status;
    unsigned menu_state;
    char title[300];
} app;

static void say(const char *text, unsigned flags)
{
    ui_message_box_run(app.win, "Notepad", text, UI_MB_OK | flags);
}

static const char *doc_name(void)
{
    const char *s = strrchr(app.path, '/');
    return app.path[0] == '\0' ? "Untitled" : s != NULL ? s + 1 : app.path;
}

// ---- Title, status bar, menu ----------------------------------------------------

static void update_title(void)
{
    char t[sizeof app.title];
    np_title(t, sizeof t, app.path, app.modified);
    if (strcmp(t, app.title) != 0) {
        strcpy(app.title, t);
        ui_window_set_title(app.win, t);
    }
}

static void update_status(void)
{
    if (!app.show_status)
        return;
    size_t s = 0, e = 0;
    ui_area_selection(app.area, &s, &e);
    unsigned ln, col;
    np_line_col(ui_widget_text(app.area), e, &ln, &col);
    char text[80];
    snprintf(text, sizeof text, "Ln %u, Col %u | %s | UTF-8", ln, col, app.crlf ? "CRLF" : "LF");
    ui_widget_set_text(app.status, text);
}

static unsigned current_menu_state(void)
{
    return (ui_widget_can_edit(app.area, UI_EDIT_UNDO) ? MS_UNDO : 0)
         | (ui_widget_can_edit(app.area, UI_EDIT_REDO) ? MS_REDO : 0)
         | (ui_widget_can_edit(app.area, UI_EDIT_CUT) ? MS_CUT : 0)
         | (ui_widget_can_edit(app.area, UI_EDIT_COPY) ? MS_COPY : 0)
         | (app.wrap ? MS_WRAP : 0) | (app.show_status ? MS_STATUS : 0);
}

// The menu is sent again only when one of its states flips.
static void update_menu(bool force)
{
    unsigned st = current_menu_state();
    if (!force && st == app.menu_state)
        return;
    app.menu_state = st;
    const unsigned C = WM_MOD_CTRL, S = WM_MOD_SHIFT;
    const uint8_t OFF = WM_MENU_DISABLED;
    wm_menu_item items[40];
    size_t n = 0;
#define ITEM(depth, flags, id, mods, key, label) \
    items[n++] = (wm_menu_item){ depth, flags, id, mods, key, label }
    ITEM(0, 0, 0, 0, 0, "File");
    ITEM(1, 0, M_NEW, C, 'n', "New");
    ITEM(1, 0, M_OPEN, C, 'o', "Open...");
    ITEM(1, 0, M_SAVE, C, 's', "Save");
    ITEM(1, 0, M_SAVE_AS, C | S, 's', "Save As...");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_EXIT, 0, 0, "Exit");
    ITEM(0, 0, 0, 0, 0, "Edit");
    ITEM(1, st & MS_UNDO ? 0 : OFF, M_UNDO, C, 'z', "Undo");
    ITEM(1, st & MS_REDO ? 0 : OFF, M_REDO, C, 'y', "Redo");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, st & MS_CUT ? 0 : OFF, M_CUT, C, 'x', "Cut");
    ITEM(1, st & MS_COPY ? 0 : OFF, M_COPY, C, 'c', "Copy");
    ITEM(1, 0, M_PASTE, C, 'v', "Paste");
    ITEM(1, st & MS_COPY ? 0 : OFF, M_DELETE, 0, 0, "Delete");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, OFF, M_FIND, C, 'f', "Find...");              // 9.4d4 enables these
    ITEM(1, OFF, M_FIND_NEXT, 0, WM_KEY_HID(0x3C), "Find Next");
    ITEM(1, OFF, M_FIND_PREV, S, WM_KEY_HID(0x3C), "Find Previous");
    ITEM(1, OFF, M_REPLACE, C, 'h', "Replace...");
    ITEM(1, OFF, M_GOTO, C, 'g', "Go To...");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_SELECT_ALL, C, 'a', "Select All");
    ITEM(1, OFF, M_TIMEDATE, 0, WM_KEY_HID(0x3E), "Time/Date");
    ITEM(0, 0, 0, 0, 0, "Format");
    ITEM(1, st & MS_WRAP ? WM_MENU_CHECKED : 0, M_WRAP, 0, 0, "Word Wrap");
    ITEM(1, OFF, M_FONT, 0, 0, "Font...");
    ITEM(0, 0, 0, 0, 0, "View");
    ITEM(1, st & MS_STATUS ? WM_MENU_CHECKED : 0, M_STATUS, 0, 0, "Status Bar");
    ITEM(0, 0, 0, 0, 0, "Help");
    ITEM(1, 0, M_ABOUT, 0, 0, "About");
#undef ITEM
    ui_window_set_menu(app.win, items, n);
}

static void refresh(void)
{
    update_title();
    update_status();
    update_menu(false);
}

// ---- Layout ---------------------------------------------------------------------

static void layout(int w, int h)
{
    int sh = app.show_status ? STATUS_H : 0;
    ui_widget_move(app.area, 0, 0, w, h - sh > 16 ? h - sh : 16);
    ui_widget_show(app.status, app.show_status);
    ui_widget_move(app.status, 4, h - sh + 2, w - 8, sh - 4 > 1 ? sh - 4 : 1);
}

static void relayout(void)
{
    int x, y, w, h;
    ui_widget_rect(app.win, &x, &y, &w, &h);
    layout(w, h);
}

// ---- Files ----------------------------------------------------------------------

static bool save_to(const char *path)
{
    char err[120];
    if (np_save(path, ui_widget_text(app.area), app.crlf, err, sizeof err) != 0) {
        char text[400];
        snprintf(text, sizeof text, "Can't save %s: %s", path, err);
        say(text, UI_MB_ERROR);
        return false;
    }
    app.modified = false;
    refresh();
    return true;
}

static bool save_as(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s", app.path[0] != '\0' ? app.path : "/sd/");
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Save As", FILTER, path, sizeof path) != UI_ID_OK)
        return false;
    char old[sizeof app.path];
    strcpy(old, app.path);
    snprintf(app.path, sizeof app.path, "%s", path);
    if (!save_to(path)) {
        strcpy(app.path, old);
        return false;
    }
    update_title();
    return true;
}

static bool save(void)
{
    return app.path[0] == '\0' ? save_as() : save_to(app.path);
}

// True when it's fine to drop the text: unmodified, or the user saved or declined.
static bool confirm_discard(void)
{
    if (!app.modified)
        return true;
    char text[300];
    snprintf(text, sizeof text, "Save changes to %s?", doc_name());
    switch (ui_message_box_run(app.win, "Notepad", text, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES:
        return save();
    case UI_ID_NO:
        return true;
    default:
        return false;
    }
}

// Put text (NUL-ended, "\n" line ends) in the area as a fresh document.
static void install(const char *text, const char *path, bool crlf)
{
    if (ui_widget_set_text(app.area, text) != 0)
        ui_widget_set_text(app.area, "");
    snprintf(app.path, sizeof app.path, "%s", path);
    app.crlf = crlf;
    app.modified = false;
    refresh();
}

// Load path. A missing file is a new one under that name; any other error is
// reported and leaves an empty Untitled document.
static void do_open(const char *path)
{
    np_doc d;
    char err[160] = "";
    if (np_load(path, &d, err, sizeof err) == 0) {
        install(d.text, path, d.crlf);
        free(d.text);
    } else if (errno == ENOENT) {
        install("", path, false);
    } else {
        char text[500];
        snprintf(text, sizeof text, "Can't open %s: %s", path, err);
        say(text, UI_MB_ERROR);
        install("", "", false);
    }
}

static void cmd_new(void)
{
    if (confirm_discard())
        install("", "", false);
}

static void cmd_open(void)
{
    if (!confirm_discard())
        return;
    char path[256];
    snprintf(path, sizeof path, "%s", app.path[0] != '\0' ? app.path : "/sd/");
    if (ui_file_dialog_run(app.win, UI_FILE_OPEN, "Open", FILTER, path, sizeof path) != UI_ID_OK)
        return;
    do_open(path);
}

static void quit(void)
{
    if (!confirm_discard())
        return;
    ui_widget_destroy(app.win);
    ui_quit();
}

// ---- Edit and view --------------------------------------------------------------

static void cmd_edit(ui_edit_cmd cmd)
{
    ui_widget *w = ui_window_focused(app.win);
    ui_widget_edit(w != NULL ? w : app.area, cmd);
    refresh();
}

static void cmd_delete(void)
{
    size_t s, e;
    if (ui_area_selection(app.area, &s, &e) == 0 && s != e) {
        ui_area_replace(app.area, s, e, "");
        app.modified = true;          // program calls are silent: no UI_CHANGED
        refresh();
    }
}

// ---- Events ---------------------------------------------------------------------

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_NEW: cmd_new(); break;
    case M_OPEN: cmd_open(); break;
    case M_SAVE: save(); break;
    case M_SAVE_AS: save_as(); break;
    case M_EXIT: quit(); break;
    case M_UNDO: cmd_edit(UI_EDIT_UNDO); break;
    case M_REDO: cmd_edit(UI_EDIT_REDO); break;
    case M_CUT: cmd_edit(UI_EDIT_CUT); break;
    case M_COPY: cmd_edit(UI_EDIT_COPY); break;
    case M_PASTE: cmd_edit(UI_EDIT_PASTE); break;
    case M_SELECT_ALL: cmd_edit(UI_EDIT_SELECT_ALL); break;
    case M_DELETE: cmd_delete(); break;
    case M_WRAP:
        app.wrap = !app.wrap;
        ui_area_set_wrap(app.area, app.wrap);
        update_menu(false);
        break;
    case M_STATUS:
        app.show_status = !app.show_status;
        relayout();
        refresh();
        break;
    case M_ABOUT: say("Notepad\nAce of Clubs", UI_MB_INFO); break;
    default: break;
    }
}

static void on_area(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)arg; (void)user;
    if (event == UI_CHANGED)
        app.modified = true;
    refresh();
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

// ---- Start ----------------------------------------------------------------------

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: notepad [file]\n");
        return 2;
    }
    app.wrap = app.show_status = true;
    if (ui_init() != 0) {
        fprintf(stderr, "notepad: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.win = ui_window_new("Untitled - Notepad", 560, 360, UI_RESIZABLE);
    if (app.win != NULL) {
        app.area = ui_area_new(app.win, 0, 0, 100, 100, 0);
        app.status = ui_label_new(app.win, 4, 0, 100, 12, "");
    }
    if (app.win == NULL || app.area == NULL || app.status == NULL) {
        fprintf(stderr, "notepad: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_area_set_max_length(app.area, NP_MAX);
    ui_on(app.area, UI_CHANGED, on_area, NULL);
    ui_on(app.area, UI_AREA_CURSOR, on_area, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    strcpy(app.title, "Untitled - Notepad");
    relayout();
    update_menu(true);
    if (argc == 2)
        do_open(argv[1]);
    update_status();
    ui_widget_focus(app.area);
    int status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
