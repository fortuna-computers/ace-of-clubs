// pixed: the pixel art editor (task 9.10b). One window: tools, palette and
// preview on the left, the zoomed canvas with scroll bars, a status bar.
// The core (px_image, px_tools, px_undo, px_fvb...) knows nothing of the UI;
// this file wires it to the widgets, the menus and the files.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wm_client.h>

#include "pixed.h"
#include "px_canvas.h"
#include "px_fvb.h"
#include "px_palette.h"
#include "px_text.h"
#include "px_tools.h"
#include "ui.h"

#define PANEL_W 112
#define STATUS_H 16
#define PREVIEW 96
#define FILTER "FVB images|*.fvb;*.fvb.gz|All files|*"
#define DEFAULT_SIZE "32x32"

enum {
    M_NEW = 1, M_OPEN, M_SAVE, M_SAVE_AS, M_EXIT,
    M_UNDO, M_REDO,
    M_ZOOM_IN, M_ZOOM_OUT, M_GRID, M_STATUS,
    M_TOOL0,                       // + px_tool
    M_CANVAS = M_TOOL0 + PX_TOOLS, M_FLIP_H, M_FLIP_V, M_CLEAR, M_TRANSPARENT, M_OPAQUE,
    M_ABOUT,
};

static const char *const TOOL_NAMES[PX_TOOLS] = {
    "Pencil", "Line", "Rect", "Filled", "Fill", "Pick",
};
static const char *const TOOL_MENU[PX_TOOLS] = {
    "Pencil", "Line", "Rectangle", "Filled Rectangle", "Fill", "Pick Color",
};

static struct {
    px_doc doc;
    ui_window *win;
    ui_widget *group, *radios[PX_TOOLS], *palette, *preview, *canvas, *vbar, *hbar, *status;
    int ox, oy;                    // the view's first cell
    int slot;                      // the preview's card image slot, -1: none
    bool show_status;
    char size_text[16];            // the last size asked for
    char title[300];
    unsigned menu_state;           // what the menu was last sent for
    int px, py;                    // the pointer's cell, -1: outside
} app;

// ---- Small helpers --------------------------------------------------------------

static void say(const char *text, unsigned flags)
{
    ui_message_box_run(app.win, "Pixel Editor", text, UI_MB_OK | flags);
}

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL ? s + 1 : path;
}

static const char *doc_name(void)
{
    return app.doc.path[0] != '\0' ? base_name(app.doc.path) : "Untitled";
}

// ---- Status, title, menus -------------------------------------------------------

static void update_status(void)
{
    char s[80];
    int color = app.px >= 0 ? px_get(&app.doc.im, app.px, app.py) : 0;
    px_status(s, sizeof s, app.px, app.py, color, app.doc.im.w, app.doc.im.h, app.doc.zoom);
    ui_widget_set_text(app.status, s);
}

static void update_title(void)
{
    char t[sizeof app.title];
    px_title(t, sizeof t, app.doc.path, app.doc.modified);
    if (strcmp(t, app.title) != 0) {
        strcpy(app.title, t);
        ui_window_set_title(app.win, t);
    }
}

#define MS_UNDO 0x01
#define MS_REDO 0x02
#define MS_GRID 0x04
#define MS_STATUS 0x08
#define MS_TRANSP 0x10
#define MS_TOOL_SHIFT 8

static unsigned current_menu_state(void)
{
    return (px_undo_can_undo(app.doc.undo) ? MS_UNDO : 0)
         | (px_undo_can_redo(app.doc.undo) ? MS_REDO : 0)
         | (app.doc.grid ? MS_GRID : 0) | (app.show_status ? MS_STATUS : 0)
         | (app.doc.im.transparent != PX_NO_TRANSPARENT ? MS_TRANSP : 0)
         | ((unsigned)app.doc.tool << MS_TOOL_SHIFT);
}

// The menu is sent again only when one of its states flips.
static void update_menu(bool force)
{
    unsigned st = current_menu_state();
    if (!force && st == app.menu_state)
        return;
    app.menu_state = st;
    const unsigned C = WM_MOD_CTRL;
    wm_menu_item items[40];
    size_t n = 0;
#define ITEM(depth, flags, id, mods, key, label) \
    items[n++] = (wm_menu_item){ depth, flags, id, mods, key, label }
    ITEM(0, 0, 0, 0, 0, "File");
    ITEM(1, 0, M_NEW, C, 'n', "New...");
    ITEM(1, 0, M_OPEN, C, 'o', "Open...");
    ITEM(1, 0, M_SAVE, C, 's', "Save");
    ITEM(1, 0, M_SAVE_AS, C | WM_MOD_SHIFT, 's', "Save As...");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_EXIT, 0, 0, "Exit");
    ITEM(0, 0, 0, 0, 0, "Edit");
    ITEM(1, st & MS_UNDO ? 0 : WM_MENU_DISABLED, M_UNDO, C, 'z', "Undo");
    ITEM(1, st & MS_REDO ? 0 : WM_MENU_DISABLED, M_REDO, C, 'y', "Redo");
    ITEM(0, 0, 0, 0, 0, "View");
    ITEM(1, 0, M_ZOOM_IN, C, '=', "Zoom In");
    ITEM(1, 0, M_ZOOM_OUT, C, '-', "Zoom Out");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, st & MS_GRID ? WM_MENU_CHECKED : 0, M_GRID, 0, 0, "Grid");
    ITEM(1, st & MS_STATUS ? WM_MENU_CHECKED : 0, M_STATUS, 0, 0, "Status Bar");
    ITEM(0, 0, 0, 0, 0, "Tools");
    for (int t = 0; t < PX_TOOLS; t++)
        ITEM(1, (int)app.doc.tool == t ? WM_MENU_CHECKED : 0, M_TOOL0 + t, 0, 0, TOOL_MENU[t]);
    ITEM(0, 0, 0, 0, 0, "Image");
    ITEM(1, 0, M_CANVAS, 0, 0, "Canvas Size...");
    ITEM(1, 0, M_FLIP_H, 0, 0, "Flip Horizontal");
    ITEM(1, 0, M_FLIP_V, 0, 0, "Flip Vertical");
    ITEM(1, 0, M_CLEAR, 0, 0, "Clear");
    ITEM(1, WM_MENU_SEPARATOR, 0, 0, 0, "");
    ITEM(1, 0, M_TRANSPARENT, 0, 0, "Transparent: Primary Color");
    ITEM(1, st & MS_TRANSP ? 0 : WM_MENU_DISABLED, M_OPAQUE, 0, 0, "No Transparency");
    ITEM(0, 0, 0, 0, 0, "Help");
    ITEM(1, 0, M_ABOUT, 0, 0, "About");
#undef ITEM
    ui_window_set_menu(app.win, items, n);
}

// ---- The preview ----------------------------------------------------------------

static void upload_preview(void)
{
    if (app.slot < 0)
        return;
    uint8_t *buf;
    size_t n;
    if (px_fvb_encode(&app.doc.im, &buf, &n) != 0) {
        fprintf(stderr, "pixed: can't encode the preview: out of memory\n");
        return;
    }
    if (wm_upload(app.slot, buf, n) != 0)
        fprintf(stderr, "pixed: can't upload the preview: %s\n", strerror(errno));
    else
        ui_image_set(app.preview, app.slot, app.doc.im.w, app.doc.im.h);
    free(buf);
}

// ---- Layout, zoom and scrolling -------------------------------------------------

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// Scroll ranges follow the image, the zoom and the canvas size.
static void update_scroll(void)
{
    int cols, rows;
    px_canvas_view_cells(app.canvas, &cols, &rows);
    app.ox = clamp(app.ox, 0, app.doc.im.w > cols ? app.doc.im.w - cols : 0);
    app.oy = clamp(app.oy, 0, app.doc.im.h > rows ? app.doc.im.h - rows : 0);
    ui_scroll_set(app.hbar, 0, app.doc.im.w, cols, app.ox);
    ui_scroll_set(app.vbar, 0, app.doc.im.h, rows, app.oy);
    px_canvas_set_origin(app.canvas, app.ox, app.oy);
}

static void layout(int w, int h)
{
    int sh = app.show_status ? STATUS_H : 0;
    int cw = w - PANEL_W - UI_SCROLL_SIZE, ch = h - sh - UI_SCROLL_SIZE;
    if (cw < 16) cw = 16;
    if (ch < 16) ch = 16;
    ui_widget_move(app.canvas, PANEL_W, 0, cw, ch);
    ui_widget_move(app.vbar, PANEL_W + cw, 0, UI_SCROLL_SIZE, ch);
    ui_widget_move(app.hbar, PANEL_W, ch, cw, UI_SCROLL_SIZE);
    ui_widget_show(app.status, app.show_status);
    ui_widget_move(app.status, 4, h - sh + 1, w - 8, sh - 2);
    update_scroll();
}

static void relayout(void)
{
    int x, y, w, h;
    ui_widget_rect(app.win, &x, &y, &w, &h);
    layout(w, h);
}

static void fit_view(void)
{
    int x, y, w, h;
    ui_widget_rect(app.canvas, &x, &y, &w, &h);
    app.doc.zoom = px_fit_zoom(app.doc.im.w, app.doc.im.h, w, h);
    app.ox = app.oy = 0;
}

static void set_zoom(int z)
{
    if (z < 1 || z > 32 || z == app.doc.zoom)
        return;
    int cols, rows;
    px_canvas_view_cells(app.canvas, &cols, &rows);
    int cx = app.ox + cols / 2, cy = app.oy + rows / 2;       // the center cell stays centered
    app.doc.zoom = z;
    px_canvas_view_cells(app.canvas, &cols, &rows);
    app.ox = cx - cols / 2;
    app.oy = cy - rows / 2;
    update_scroll();
    px_canvas_refresh(app.canvas);
    update_status();
}

// ---- State changes --------------------------------------------------------------

// The image changed in some way (any command): preview, title, menu.
static void changed(bool modified)
{
    if (modified)
        app.doc.modified = true;
    upload_preview();
    update_title();
    update_menu(false);
    update_status();
}

static void select_tool(px_tool t)
{
    app.doc.tool = t;
    ui_radio_set(app.radios[t]);
    update_menu(false);
}

// ---- Canvas and palette hooks ---------------------------------------------------

static void on_edited(void *user)
{
    (void)user;
    changed(true);
}

static void on_pointer(void *user, int x, int y)
{
    (void)user;
    app.px = x;
    app.py = y;
    update_status();
}

static void on_picked(void *user, int button, int color)
{
    (void)user;
    if (button == UI_BUTTON_LEFT)
        app.doc.primary = color;
    else
        app.doc.secondary = color;
    px_palette_refresh(app.palette);
}

static void on_scrolled(void *user, int dx, int dy)
{
    (void)user;
    app.ox += dx;
    app.oy += dy;
    update_scroll();
}

static void on_palette(void *user)
{
    (void)user;
}

static void on_scrollbar(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    if (w == app.hbar)
        app.ox = ui_scroll_value(app.hbar);
    else
        app.oy = ui_scroll_value(app.vbar);
    px_canvas_set_origin(app.canvas, app.ox, app.oy);
}

static void on_tool_radio(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg;
    app.doc.tool = (px_tool)(intptr_t)user;
    update_menu(false);
}

// ---- Files ----------------------------------------------------------------------

// Ask what to do with unsaved changes. true: go on (saved, or discarded).
static bool save_as(void);

static bool save(void)
{
    if (app.doc.path[0] == '\0')
        return save_as();
    char err[80];
    if (px_save(app.doc.path, &app.doc.im, err, sizeof err) != 0) {
        char text[400];
        snprintf(text, sizeof text, "Can't save %s: %s", doc_name(), err);
        say(text, UI_MB_ERROR);
        return false;
    }
    app.doc.modified = false;
    update_title();
    return true;
}

static bool save_as(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s", app.doc.path[0] != '\0' ? app.doc.path : "/sd/");
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Save As", FILTER, path, sizeof path) != UI_ID_OK)
        return false;
    if (strchr(base_name(path), '.') == NULL && strlen(path) + 5 <= sizeof path)
        strcat(path, ".fvb");
    char old[sizeof app.doc.path];
    strcpy(old, app.doc.path);
    snprintf(app.doc.path, sizeof app.doc.path, "%s", path);
    if (!save()) {
        strcpy(app.doc.path, old);
        return false;
    }
    return true;
}

static bool confirm_discard(void)
{
    if (!app.doc.modified)
        return true;
    char text[300];
    snprintf(text, sizeof text, "Save changes to %s?", doc_name());
    switch (ui_message_box_run(app.win, "Pixel Editor", text,
                               UI_MB_YES_NO_CANCEL | UI_MB_QUESTION)) {
    case UI_ID_YES:
        return save();
    case UI_ID_NO:
        return true;
    default:
        return false;
    }
}

// Replace the document's image (taking its pixels) and show it from the start.
static void install(px_image *im, const char *path)
{
    px_image_free(&app.doc.im);
    app.doc.im = *im;
    snprintf(app.doc.path, sizeof app.doc.path, "%s", path);
    app.doc.modified = false;
    px_undo_clear(app.doc.undo);
    fit_view();
    update_scroll();
    px_canvas_refresh(app.canvas);
    px_palette_refresh(app.palette);
    app.px = app.py = -1;
    changed(false);
}

static void do_open(const char *path)
{
    px_image im;
    char err[80];
    if (px_load(path, &im, err, sizeof err) != 0) {
        char text[400];
        snprintf(text, sizeof text, "Can't open %s: %s", base_name(path), err);
        say(text, UI_MB_ERROR);
        return;
    }
    install(&im, path);
}

static void cmd_open(void)
{
    if (!confirm_discard())
        return;
    char path[256];
    snprintf(path, sizeof path, "%s", app.doc.path[0] != '\0' ? app.doc.path : "/sd/");
    if (ui_file_dialog_run(app.win, UI_FILE_OPEN, "Open", FILTER, path, sizeof path) != UI_ID_OK)
        return;
    do_open(path);
}

// Ask for "WxH" until it parses or the user cancels.
static bool ask_size(const char *title, const char *initial, int *w, int *h)
{
    char buf[16];
    snprintf(buf, sizeof buf, "%s", initial);
    for (;;) {
        if (ui_input_box_run(app.win, title, "Size (width x height):", buf, 0, buf, sizeof buf)
            != UI_ID_OK)
            return false;
        if (px_parse_size(buf, w, h) == 0)
            return true;
        say("Enter a size like 32x32, up to 640x480", UI_MB_WARNING);
    }
}

static void cmd_new(void)
{
    if (!confirm_discard())
        return;
    int w, h;
    if (!ask_size("New", app.size_text, &w, &h))
        return;
    snprintf(app.size_text, sizeof app.size_text, "%dx%d", w, h);
    px_image im;
    if (px_image_init(&im, w, h, app.doc.secondary) != 0) {
        say("Not enough memory for that image", UI_MB_ERROR);
        return;
    }
    install(&im, "");
}

// ---- Image commands -------------------------------------------------------------

static void cmd_canvas(void)
{
    char cur[16];
    snprintf(cur, sizeof cur, "%dx%d", app.doc.im.w, app.doc.im.h);
    int w, h;
    if (!ask_size("Canvas Size", cur, &w, &h) || (w == app.doc.im.w && h == app.doc.im.h))
        return;
    px_image before = app.doc.im;
    if (px_image_init(&app.doc.im, before.w, before.h, 0) != 0) {   // a copy to keep for undo
        app.doc.im = before;
        say("Not enough memory for that image", UI_MB_ERROR);
        return;
    }
    memcpy(app.doc.im.pix, before.pix, (size_t)before.w * before.h);
    app.doc.im.transparent = before.transparent;
    if (px_canvas_size(&app.doc.im, w, h, app.doc.secondary) != 0) {
        px_image_free(&app.doc.im);
        app.doc.im = before;
        say("Not enough memory for that image", UI_MB_ERROR);
        return;
    }
    if (px_undo_canvas(app.doc.undo, &before, w, h, app.doc.secondary) != 0)
        fprintf(stderr, "pixed: can't record the undo step: out of memory\n");
    px_image_free(&before);
    update_scroll();
    px_canvas_refresh(app.canvas);
    changed(true);
}

static void cmd_flip(bool horizontal)
{
    px_flip(&app.doc.im, horizontal);
    px_undo_flip(app.doc.undo, horizontal);
    px_canvas_refresh(app.canvas);
    changed(true);
}

static void cmd_clear(void)
{
    px_image *im = &app.doc.im;
    px_image before;
    if (px_image_init(&before, im->w, im->h, 0) != 0) {
        say("Not enough memory to clear the image", UI_MB_ERROR);
        return;
    }
    memcpy(before.pix, im->pix, (size_t)im->w * im->h);
    memset(im->pix, app.doc.secondary, (size_t)im->w * im->h);
    px_undo_pixels(app.doc.undo, &before, (px_rect){ 0, 0, im->w, im->h });
    px_image_free(&before);
    px_canvas_refresh(app.canvas);
    changed(true);
}

static void cmd_transparent(int index)
{
    px_undo_transparent(app.doc.undo, app.doc.im.transparent);
    app.doc.im.transparent = (uint8_t)index;
    px_canvas_refresh(app.canvas);
    px_palette_refresh(app.palette);
    changed(true);
}

static void cmd_undo(bool redo)
{
    px_rect r = redo ? px_undo_redo(app.doc.undo, &app.doc.im)
                     : px_undo_undo(app.doc.undo, &app.doc.im);
    if (r.w == 0)
        return;
    update_scroll();
    px_canvas_refresh(app.canvas);
    px_palette_refresh(app.palette);
    changed(true);
}

static void quit(void)
{
    if (!confirm_discard())
        return;
    ui_widget_destroy(app.win);
    ui_quit();
}

// ---- Menu and window events -----------------------------------------------------

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    int id = *(int *)arg;
    if (px_canvas_busy(app.canvas))
        return;                               // the mouse is drawing: not now
    switch (id) {
    case M_NEW: cmd_new(); break;
    case M_OPEN: cmd_open(); break;
    case M_SAVE: save(); break;
    case M_SAVE_AS: save_as(); break;
    case M_EXIT: quit(); break;
    case M_UNDO: cmd_undo(false); break;
    case M_REDO: cmd_undo(true); break;
    case M_ZOOM_IN: set_zoom(app.doc.zoom * 2); break;
    case M_ZOOM_OUT: set_zoom(app.doc.zoom / 2); break;
    case M_GRID:
        app.doc.grid = !app.doc.grid;
        px_canvas_refresh(app.canvas);
        update_menu(false);
        break;
    case M_STATUS:
        app.show_status = !app.show_status;
        relayout();
        update_menu(false);
        break;
    case M_CANVAS: cmd_canvas(); break;
    case M_FLIP_H: cmd_flip(true); break;
    case M_FLIP_V: cmd_flip(false); break;
    case M_CLEAR: cmd_clear(); break;
    case M_TRANSPARENT: cmd_transparent(app.doc.primary); break;
    case M_OPAQUE: cmd_transparent(PX_NO_TRANSPARENT); break;
    case M_ABOUT:
        say("Pixel Editor\n\nDraws 16-color images in the card's FVB format.", UI_MB_INFO);
        break;
    default:
        if (id >= M_TOOL0 && id < M_TOOL0 + PX_TOOLS)
            select_tool((px_tool)(id - M_TOOL0));
        break;
    }
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (!px_canvas_busy(app.canvas))
        quit();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    upload_preview();
}

// ---- Start ----------------------------------------------------------------------

static bool build(void)
{
    app.win = ui_window_new("Pixel Editor", 560, 400, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    int y = 4;
    app.group = ui_group_new(app.win, 4, y, PANEL_W - 8, 6 * 18 + 18, "Tools");
    for (int t = 0; t < PX_TOOLS && app.group != NULL; t++) {
        app.radios[t] = ui_radio_new(app.group, 4, 2 + t * 18, PANEL_W - 20, 16, TOOL_NAMES[t]);
        if (app.radios[t] != NULL)
            ui_on(app.radios[t], UI_CHANGED, on_tool_radio, (void *)(intptr_t)t);
    }
    y += 6 * 18 + 22;
    px_canvas_hooks hooks = { on_edited, on_pointer, on_picked, on_scrolled };
    app.palette = px_palette_new(app.win, 4, y, &app.doc, on_palette, NULL);
    y += PX_PAL_HEIGHT + 6;
    app.slot = wm_image_alloc();
    app.preview = ui_image_new(app.win, 4, y, PREVIEW, PREVIEW, -1, 1, 1);
    if (app.preview != NULL)
        ui_image_set_frame(app.preview, true);
    app.canvas = px_canvas_new(app.win, PANEL_W, 0, 300, 300, &app.doc, &hooks, NULL);
    app.vbar = ui_scroll_new(app.win, 0, 0, UI_SCROLL_SIZE, 100, true);
    app.hbar = ui_scroll_new(app.win, 0, 0, 100, UI_SCROLL_SIZE, false);
    app.status = ui_label_new(app.win, 0, 0, 100, 12, "");
    if (app.group == NULL || app.palette == NULL || app.preview == NULL || app.canvas == NULL
        || app.vbar == NULL || app.hbar == NULL || app.status == NULL)
        return false;
    ui_on(app.vbar, UI_CHANGED, on_scrollbar, NULL);
    ui_on(app.hbar, UI_CHANGED, on_scrollbar, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    return true;
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: pixed [file]\n");
        return 2;
    }
    app.doc.tool = PX_PENCIL;
    app.doc.primary = 0;
    app.doc.secondary = 15;
    app.doc.zoom = 1;
    app.doc.grid = true;
    app.show_status = true;
    app.slot = -1;
    app.px = app.py = -1;
    snprintf(app.size_text, sizeof app.size_text, "%s", DEFAULT_SIZE);
    app.doc.undo = px_undo_new();
    if (app.doc.undo == NULL || px_image_init(&app.doc.im, 32, 32, app.doc.secondary) != 0) {
        fprintf(stderr, "pixed: out of memory\n");
        return 1;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "pixed: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "pixed: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_radio_set(app.radios[PX_PENCIL]);
    relayout();
    fit_view();
    update_scroll();
    app.title[0] = '\0';
    update_menu(true);
    if (argc == 2) {
        struct stat st;
        if (stat(argv[1], &st) != 0 && errno == ENOENT)    // a new image under that name
            snprintf(app.doc.path, sizeof app.doc.path, "%s", argv[1]);
        else
            do_open(argv[1]);
    }
    changed(false);
    ui_widget_focus(app.canvas);
    int status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
