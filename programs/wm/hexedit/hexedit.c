// hexedit: a hex editor (task 9.16b). One hex view (the widget ui_hex), File /
// Edit / View / Help menus and a status bar. hx_core.c and hx_file.c hold what
// doesn't need the widgets; this file wires them. Notepad is the model.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wm_client.h>

#include "ui.h"
#include "ui_doc.h"
#include "hx_core.h"
#include "hx_file.h"

#define FILTER "All files|*"
#define STATUS_H (12 + 4)
// First guess for the window size; main() widens it to the view's natural width.
#define WIN_W 520
#define WIN_H 360
#define FIND_MAX 64

enum {
    M_NEW = 1, M_OPEN, M_SAVE, M_SAVE_AS, M_EXIT,
    M_UNDO, M_REDO, M_CUT, M_COPY, M_PASTE, M_DELETE, M_SELECT_ALL,
    M_FIND, M_FIND_NEXT, M_GOTO, M_INSERT, M_STATUS, M_ABOUT,
};

// What the menu was last sent for: bits.
enum { MS_UNDO = 1, MS_REDO = 2, MS_CUT = 4, MS_COPY = 8, MS_DELETE = 16, MS_INSERT = 32, MS_STATUS = 64 };

static struct {
    ui_window *win;
    ui_widget *view, *status;
    int want_w;   // the view's natural width, read before layout() fits it to the window
    ui_doc doc;                // path, modified flag and title
    bool show_status;
    char last_find[128];       // what the user typed, for F3 and as the initial text
    uint8_t pat[FIND_MAX];
    size_t pat_len;
    bool paste_refused;        // status bar shows "Clipboard is not hex" until a cursor move
    unsigned menu_state;
} app;

static void say(const char *text, unsigned flags)
{
    ui_message_box_run(app.win, "Hex Editor", text, UI_MB_OK | flags);
}

// The selection ordered; *s == *e when there is none.
static void sel_range(size_t *s, size_t *e)
{
    size_t a, b;
    ui_hex_selection(app.view, &a, &b);
    *s = a < b ? a : b;
    *e = a < b ? b : a;
}

// ---- Title, status bar, menu ----------------------------------------------------

static void update_status(void)
{
    if (!app.show_status)
        return;
    if (app.paste_refused) {
        ui_widget_set_text(app.status, "Clipboard is not hex");
        return;
    }
    size_t n, s, e;
    const uint8_t *d = ui_hex_data(app.view, &n);
    size_t a, b;
    ui_hex_selection(app.view, &a, &b);
    sel_range(&s, &e);
    char text[96];
    hx_status(text, sizeof text, d, n, b, e - s, ui_hex_insert(app.view));
    ui_widget_set_text(app.status, text);
}

static unsigned current_menu_state(void)
{
    size_t s, e;
    sel_range(&s, &e);
    bool ins = ui_hex_insert(app.view);
    return (ui_widget_can_edit(app.view, UI_EDIT_UNDO) ? MS_UNDO : 0)
         | (ui_widget_can_edit(app.view, UI_EDIT_REDO) ? MS_REDO : 0)
         | (ui_widget_can_edit(app.view, UI_EDIT_CUT) ? MS_CUT : 0)
         | (ui_widget_can_edit(app.view, UI_EDIT_COPY) ? MS_COPY : 0)
         | (ins && e > s ? MS_DELETE : 0)
         | (ins ? MS_INSERT : 0) | (app.show_status ? MS_STATUS : 0);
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
    wm_menu_item items[32];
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
    ITEM(1, st & MS_DELETE ? 0 : OFF, M_DELETE, 0, 0, "Delete");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_FIND, C, 'f', "Find...");
    ITEM(1, 0, M_FIND_NEXT, 0, WM_KEY_HID(0x3C), "Find Next");
    ITEM(1, 0, M_GOTO, C, 'g', "Go To...");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_SELECT_ALL, C, 'a', "Select All");
    ITEM(1, st & MS_INSERT ? WM_MENU_CHECKED : 0, M_INSERT, 0, 0, "Insert Mode");
    ITEM(0, 0, 0, 0, 0, "View");
    ITEM(1, st & MS_STATUS ? WM_MENU_CHECKED : 0, M_STATUS, 0, 0, "Status Bar");
    ITEM(0, 0, 0, 0, 0, "Help");
    ITEM(1, 0, M_ABOUT, 0, 0, "About");
#undef ITEM
    ui_window_set_menu(app.win, items, n);
}

static void refresh(void)
{
    update_status();
    update_menu(false);
}

// ---- Layout ---------------------------------------------------------------------

static void layout(int w, int h)
{
    int sh = app.show_status ? STATUS_H : 0;
    ui_widget_move(app.view, 0, 0, w, h - sh > 16 ? h - sh : 16);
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

// The document's callbacks (ui_doc): the content is the hex view.

static int doc_save(void *user, const char *path, char *err, size_t errlen)
{
    (void)user;
    size_t n;
    const uint8_t *d = ui_hex_data(app.view, &n);
    return hx_save(path, d, n, err, errlen);
}

// Put data in the view as a fresh document; false when the view refuses it (out of
// memory), leaving it empty.
static bool install(const uint8_t *data, size_t n)
{
    bool ok = ui_hex_set_data(app.view, data, n) == 0;
    if (!ok)
        ui_hex_set_data(app.view, NULL, 0);
    app.paste_refused = false;
    refresh();
    return ok;
}

// Any failure leaves an empty document; a missing file fails with ENOENT (a new one).
static int doc_load(void *user, const char *path, char *err, size_t errlen)
{
    (void)user;
    uint8_t *data = NULL;
    size_t n = 0;
    if (hx_load(path, &data, &n, err, errlen) == 0) {
        bool ok = install(data, n);
        free(data);
        if (ok)
            return 0;
        snprintf(err, errlen, "not enough memory to show the file");
        errno = ENOMEM;
        return -1;
    }
    int e = errno;
    install(NULL, 0);
    errno = e;
    return -1;
}

static void cmd_new(void)
{
    if (ui_doc_confirm_discard(&app.doc)) {
        install(NULL, 0);
        ui_doc_set_path(&app.doc, "");
    }
}

static void cmd_open(void)
{
    if (ui_doc_confirm_discard(&app.doc))
        ui_doc_open(&app.doc, NULL);
}

static void quit(void)
{
    if (!ui_doc_confirm_discard(&app.doc))
        return;
    ui_widget_destroy(app.win);
    ui_quit();
}

// ---- Edit, find, go to ----------------------------------------------------------

static void cmd_edit(ui_edit_cmd cmd)
{
    ui_widget *w = ui_window_focused(app.win);
    if (w == NULL)
        w = app.view;
    app.paste_refused = false;
    // A paste that changes nothing returns 0: the clipboard wasn't hex.
    if (ui_widget_edit(w, cmd) == 0 && cmd == UI_EDIT_PASTE && w == app.view)
        app.paste_refused = true;
    refresh();
}

static void cmd_delete(void)
{
    size_t s, e;
    sel_range(&s, &e);
    if (e > s && ui_hex_insert(app.view) && ui_hex_replace(app.view, s, e, NULL, 0) == 0) {
        ui_doc_set_modified(&app.doc, true);   // program calls are silent: no UI_CHANGED
        refresh();
    }
}

static void find_again(void)
{
    size_t n, s, e;
    const uint8_t *d = ui_hex_data(app.view, &n);
    sel_range(&s, &e);
    long at = hx_find(d, n, app.pat, app.pat_len, e > s ? e : s);
    if (at < 0) {
        char t[sizeof app.last_find + 32];
        snprintf(t, sizeof t, "Cannot find %s", app.last_find);
        ui_message_box_run(app.win, "Hex Editor", t, UI_MB_OK | UI_MB_INFO);
        return;
    }
    ui_hex_select(app.view, (size_t)at, (size_t)at + app.pat_len);
    refresh();
}

static void cmd_find(void)
{
    char buf[sizeof app.last_find];
    char init[sizeof app.last_find];
    snprintf(init, sizeof init, "%s", app.last_find);
    for (;;) {
        if (ui_input_box_run(app.win, "Find", "Find (hex bytes or \"text\"):", init, 0, buf, sizeof buf)
            != UI_ID_OK)
            return;
        size_t m;
        uint8_t pat[FIND_MAX];
        if (hx_parse_find(buf, pat, sizeof pat, &m) == 0) {
            memcpy(app.pat, pat, m);
            app.pat_len = m;
            snprintf(app.last_find, sizeof app.last_find, "%s", buf);
            find_again();
            return;
        }
        say("Enter hex bytes (7F 45 4C) or \"text\"", UI_MB_ERROR);
        snprintf(init, sizeof init, "%s", buf);
    }
}

static void cmd_find_next(void)
{
    if (app.pat_len == 0)
        cmd_find();
    else
        find_again();
}

static void cmd_goto(void)
{
    size_t n, s, e, off;
    const uint8_t *d = ui_hex_data(app.view, &n);
    (void)d;
    sel_range(&s, &e);
    char init[24], buf[24];
    snprintf(init, sizeof init, "%zX", e);
    for (;;) {
        if (ui_input_box_run(app.win, "Go To", "Offset (hex):", init, 0, buf, sizeof buf) != UI_ID_OK)
            return;
        if (hx_parse_offset(buf, &off) == 0 && off <= n) {
            ui_hex_select(app.view, off, off);
            refresh();
            return;
        }
        say("The offset is not a hex number inside the file", UI_MB_ERROR);
        snprintf(init, sizeof init, "%s", buf);
    }
}

// ---- Events ---------------------------------------------------------------------

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_NEW: cmd_new(); break;
    case M_OPEN: cmd_open(); break;
    case M_SAVE: ui_doc_save(&app.doc); break;
    case M_SAVE_AS: ui_doc_save_as(&app.doc); break;
    case M_EXIT: quit(); break;
    case M_UNDO: cmd_edit(UI_EDIT_UNDO); break;
    case M_REDO: cmd_edit(UI_EDIT_REDO); break;
    case M_CUT: cmd_edit(UI_EDIT_CUT); break;
    case M_COPY: cmd_edit(UI_EDIT_COPY); break;
    case M_PASTE: cmd_edit(UI_EDIT_PASTE); break;
    case M_SELECT_ALL: cmd_edit(UI_EDIT_SELECT_ALL); break;
    case M_DELETE: cmd_delete(); break;
    case M_FIND: cmd_find(); break;
    case M_FIND_NEXT: cmd_find_next(); break;
    case M_GOTO: cmd_goto(); break;
    case M_INSERT:
        ui_hex_set_insert(app.view, !ui_hex_insert(app.view));
        refresh();
        break;
    case M_STATUS:
        app.show_status = !app.show_status;
        relayout();
        refresh();
        break;
    case M_ABOUT: say("Hex Editor\nAce of Clubs", UI_MB_INFO); break;
    default: break;
    }
}

static void on_view(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)arg; (void)user;
    if (event == UI_CHANGED)
        ui_doc_set_modified(&app.doc, true);
    app.paste_refused = false;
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

// The view made itself as wide as one full row: grow the window to match. The
// size counts when UI_RESIZED comes, which calls layout().
static void grow_window(int id, void *user)
{
    (void)id; (void)user;
    if (app.want_w != WIN_W && ui_window_resize(app.win, app.want_w, WIN_H) != 0)
        fprintf(stderr, "hexedit: can't resize the window to %dx%d: %s\n", app.want_w, WIN_H,
                strerror(errno));
}

// ---- Start ----------------------------------------------------------------------

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: hexedit [file]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "hexedit: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.win = ui_window_new("Untitled - Hex Editor", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win != NULL) {
        app.view = ui_hex_new(app.win, 0, 0, 0, 100);
        app.status = ui_label_new(app.win, 4, 0, 100, 12, "");
    }
    if (app.win == NULL || app.view == NULL || app.status == NULL) {
        fprintf(stderr, "hexedit: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    app.show_status = true;
    ui_hex_set_max_length(app.view, HX_MAX);
    ui_on(app.view, UI_CHANGED, on_view, NULL);
    ui_on(app.view, UI_HEX_CURSOR, on_view, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_doc_init(&app.doc, app.win, "Hex Editor", FILTER, doc_load, doc_save, NULL);
    // The window's position is only known once the WM has placed it (the first
    // GEOMETRY); a resize asked before that is overwritten by the placement.
    // So grow it from a short timer, to the view's natural width (w = 0 above).
    int vx, vy, vh;
    ui_widget_rect(app.view, &vx, &vy, &app.want_w, &vh);
    ui_timer(50, false, grow_window, NULL);
    relayout();
    update_menu(true);
    if (argc == 2)
        ui_doc_open(&app.doc, argv[1]);
    update_status();
    ui_widget_focus(app.view);
    int status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
