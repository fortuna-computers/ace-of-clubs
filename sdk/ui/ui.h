// The widget library (task 9.2.1): windows made of widgets, on top of the
// window manager's client library (<wm_client.h>). Retained mode: the
// program builds its widgets once; the library keeps the tree, repaints
// what changed and calls the program's callbacks. Compiled into each
// program (ACE_UI in the SDK's ace.mk / ace-program.cmake).
//
// - A window is the root widget of a tree. Every widget has a parent, a
//   position relative to it, and is clipped to it (by the graphics card,
//   at the pixel). Later children are on top of earlier ones.
// - Each widget kind is a message proc, int proc(w, msg, arg): it returns 1
//   when it handled the message, else it passes it to ui_default_proc.
//   Programs get typed functions and callbacks (ui_on); custom widgets are
//   procs too (example below).
// - Drawing happens only in UI_MSG_PAINT, with the ui_draw_* helpers, in
//   the widget's coordinates; colors come from the theme (ui_color).
// - The loop: ui_run, or the program's own poll on ui_fd() and the
//   ui_next_timeout(), calling ui_dispatch.
// - Errors: constructors return NULL, other calls -1, with errno; bad
//   arguments (NULL, a widget being destroyed, drawing outside PAINT) give
//   EINVAL and a line on stderr naming the function. Nothing aborts.
// - Not thread-safe: one thread uses the library.
//
// A custom widget, a box that counts clicks:
//
//     typedef struct { int clicks; } counter;
//
//     static int counter_proc(ui_widget *w, int msg, void *arg) {
//         counter *c = ui_widget_data(w);
//         switch (msg) {
//         case UI_MSG_PAINT: {
//             char s[16]; int x, y, cw, ch;
//             ui_widget_rect(w, &x, &y, &cw, &ch);
//             snprintf(s, sizeof s, "%d", c->clicks);
//             ui_draw_bevel(w, 0, 0, cw, ch, false);
//             ui_draw_text(w, 4, 4, s, ui_color(UI_COLOR_TEXT), -1);
//             return 1; }
//         case UI_MSG_MOUSE_UP:
//             if (((ui_mouse *)arg)->inside) { c->clicks++; ui_widget_invalidate(w); }
//             return 1;
//         }
//         return ui_default_proc(w, msg, arg);
//     }
//
//     ui_init();
//     ui_window *win = ui_window_new("Counter", 200, 100, 0);
//     ui_widget_new(win, counter_proc, 10, 10, 60, 24, sizeof(counter));
//     ui_run();
//     ui_exit();
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_proto.h"
#include "ui_theme.h"

typedef struct ui_widget ui_widget;   // opaque; a window is a ui_widget too
typedef ui_widget ui_window;

// ---- The library and the loop ----------------------------------------------

// Connect to the window manager and get the theme. 0, or -1 and errno
// (wm_connect's: ENOENT when no WM runs).
int ui_init(void);
// Destroy every window and widget (DESTROY to each), drop timers and fd
// watches, disconnect.
void ui_exit(void);
// Dispatch until ui_quit or until no window is left: 0, or -1 and errno
// (ECONNRESET: the WM is gone).
int ui_run(void);
void ui_quit(void);
// The fd to poll (POLLIN) for the WM's events, when the program runs its
// own loop; -1 when not connected.
int ui_fd(void);
// Handle everything waiting (no blocking): the WM's events, watched fds
// that are ready, due timers; then repaint what changed. 0, or -1 and errno.
int ui_dispatch(void);
// ms until the next timer is due (0: due now), -1 when there is none.
int ui_next_timeout(void);

typedef void (*ui_fd_cb)(int fd, short revents, void *user);
// Call cb when fd has events (poll's POLLIN, POLLOUT...): an id, or -1.
int ui_watch_fd(int fd, short events, ui_fd_cb cb, void *user);
int ui_unwatch_fd(int id);

typedef void (*ui_timer_cb)(int id, void *user);
// Call cb in ms milliseconds, and then every ms if repeat: an id, or -1.
// Due timers run in order of due time.
int ui_timer(int ms, bool repeat, ui_timer_cb cb, void *user);
int ui_timer_cancel(int id);

// ---- Windows ---------------------------------------------------------------

#define UI_RESIZABLE 0x01             // otherwise fixed (no resizing, no maximize)

// A new window, its client part w x h, placed by the WM.
ui_window *ui_window_new(const char *title, int w, int h, unsigned flags);
int ui_window_set_title(ui_window *win, const char *title);
// Ask the WM for a new client size w x h, the top-left corner kept (the
// library's last GEOMETRY position). The WM decides: the size counts when
// UI_RESIZED comes. 0, or -1 and errno (EINVAL: not a window, w or h not
// 1-32767).
int ui_window_resize(ui_window *win, int w, int h);
// Menus in the WM's menu bar (wm_menu_item in wm_proto.h); picks come as
// UI_MENU. n 0 removes them.
int ui_window_set_menu(ui_window *win, const wm_menu_item *items, size_t n);
// The WM's window id, for direct <wm_client.h> calls.
int ui_window_id(ui_window *win);
// The widget that gets UI_MSG_DEFAULT_KEY on Enter (default) or Esc
// (cancel), when no focused widget handled the key; NULL: none.
int ui_window_set_default(ui_window *win, ui_widget *w);
int ui_window_set_cancel(ui_window *win, ui_widget *w);
// The current default widget (NULL: none, or not a window).
ui_widget *ui_window_default(ui_window *win);
// The window's focused widget (NULL: none, or not a window): an Edit
// menu's target (ui_widget_edit).
ui_widget *ui_window_focused(ui_window *win);

// ---- Dialogs (task 9.2.12a) -------------------------------------------------
// A dialog is a window the WM keeps modal over its owner: the owner gets
// no input while the dialog is open (the program's other windows do), and
// its close box and the user's clicks bring the dialog up. Destroying the
// owner (or ui_exit) ends its dialogs first, newest first, with -1 and
// ECANCELED; the WM going ends them with -1 and ECONNRESET.

// Results of dialogs (UI_DIALOG_DONE's int, ui_dialog_run's return).
enum { UI_ID_OK = 1, UI_ID_CANCEL, UI_ID_YES, UI_ID_NO };

// A modal window over owner (a window, maybe a dialog; NULL: no owner,
// centered on the screen, blocks nothing), client part w x h (both > 0),
// placed by the WM (centered over the owner); flags as ui_window_new. Fill
// it with widgets like any window. Its close box, and Esc when no cancel
// widget is set, end it with UI_ID_CANCEL (a UI_CLOSE callback replaces
// the close box's). NULL and errno (EINVAL: a bad size, an owner that is
// not a window).
ui_window *ui_dialog_new(ui_window *owner, const char *title, int w, int h, unsigned flags);
// Close it with result (>= 0): UI_DIALOG_DONE (arg int *) on the dialog,
// then it is destroyed (its widgets are freed after the dispatch, like
// ui_widget_destroy; the window goes from the screen at once). 0, or -1
// and errno (EINVAL: not a dialog, already ended, result < 0).
// ui_widget_destroy on a dialog that hasn't ended = ui_dialog_end(dlg,
// UI_ID_CANCEL).
int ui_dialog_end(ui_window *dlg, int result);
// Run a nested loop (timers, fd watches and the other windows go on) until
// dlg ends: its result, or -1 and errno (ECANCELED: its owner was
// destroyed or ui_quit ran; ECONNRESET: the WM is gone; EINVAL: not a
// dialog, or one that ended). UI_DIALOG_DONE still fires first. Nested
// runs return in order: one whose dialog ended while an inner run goes on
// returns its result when the inner one has returned. ui_quit ends every
// running dialog with ECANCELED, and stays set for the outer ui_run.
int ui_dialog_run(ui_window *dlg);

// ---- Widgets ---------------------------------------------------------------

typedef int (*ui_proc)(ui_widget *w, int msg, void *arg);

// A widget in parent (a window or another widget) at x, y (parent's
// coordinates), with a private block of data_size bytes for its proc,
// zeroed. The proc gets UI_MSG_CREATE.
ui_widget *ui_widget_new(ui_widget *parent, ui_proc proc, int x, int y, int w, int h,
                         size_t data_size);
void *ui_widget_data(ui_widget *w);
int ui_default_proc(ui_widget *w, int msg, void *arg);
// Destroy w and its children (DESTROY to each, children first). Deferred
// until the current dispatch returns, so callbacks never see a freed
// widget; meanwhile calls on it give EINVAL. A window: it closes.
int ui_widget_destroy(ui_widget *w);
// Move and resize (UI_MSG_RESIZE when the size changed). A window can't.
// The size becomes explicit: the widget is no longer auto-sized.
int ui_widget_move(ui_widget *w, int x, int y, int width, int height);
// Position in the parent and size; any pointer may be NULL.
void ui_widget_rect(ui_widget *w, int *x, int *y, int *width, int *height);
ui_widget *ui_widget_parent(ui_widget *w);   // NULL for a window
ui_window *ui_widget_window(ui_widget *w);
// Disabled widgets (themselves or through a parent) get no input and draw
// greyed (UI_MSG_ENABLE tells them).
int ui_widget_enable(ui_widget *w, bool on);
int ui_widget_show(ui_widget *w, bool on);
bool ui_widget_enabled(ui_widget *w);         // itself and every parent
bool ui_widget_visible(ui_widget *w);         // itself and every parent

#define UI_FOCUSABLE 0x01             // takes the keyboard focus (Tab, a click)
#define UI_MNEMONIC 0x02              // reserved, unused in 9.2
int ui_widget_set_flags(ui_widget *w, unsigned flags);
// Tab order: creation order unless set; lower first, ties in creation order.
int ui_widget_set_tab_index(ui_widget *w, int n);
int ui_widget_focus(ui_widget *w);
// Focused in its window, and the window has the keyboard.
bool ui_widget_has_focus(ui_widget *w);
// A built-in font, 0-4 (default 0: 7x14), or a slot from ui_font_load (ui_font.h). Auto-sized
// widgets refit.
int ui_widget_set_font(ui_widget *w, int slot);
// The widget's text (caption or contents; every widget can hold one),
// UTF-8, copied. Sends UI_MSG_SET_TEXT; auto-sized dimensions are
// recomputed (UI_MSG_FIT). Never calls the program's callbacks. 0, or -1
// and errno: EINVAL for invalid UTF-8, or what the widget's proc refused
// with.
int ui_widget_set_text(ui_widget *w, const char *utf8);
// Never NULL ("" when none); valid until the next change of the text.
const char *ui_widget_text(ui_widget *w);
// Repaint w (and what lies on it) at the end of this dispatch.
void ui_widget_invalidate(ui_widget *w);
// The same for the part x, y, width x height of w (widget coordinates), cut
// to the widget; UI_MSG_PAINT's rectangle tells the proc what to draw.
void ui_widget_invalidate_rect(ui_widget *w, int x, int y, int width, int height);
// The mouse goes to w until every button is up (a press does this itself).
int ui_widget_capture(ui_widget *w);
void ui_widget_set_user(ui_widget *w, void *user);
void *ui_widget_user(ui_widget *w);

// ---- Program callbacks -----------------------------------------------------

// Events for ui_on. Widgets' own events (UI_CLICKED...) are numbered from
// UI_EVENT_WIDGET up.
enum {
    UI_CLOSE = 1,     // window: its close box; with no callback the window is destroyed
    UI_RESIZED,       // window: new client size (arg: ui_size *)
    UI_MENU,          // window: a menu item picked (arg: int *, the item's id)
    UI_FOCUS,         // window: got or lost the keyboard (arg: bool *)
    UI_LOST,          // window: the card's images and fonts are gone (kshell): upload yours again
    UI_MENU_CLOSED,   // any widget: its popup menu closed, after its UI_MENU if picked (arg NULL)
    UI_CONTEXT,       // any widget: its context menu is asked for (arg: ui_context *)
    UI_DIALOG_DONE,   // dialog: it ended (arg: int *, the result; -1 when aborted, errno set)
    UI_DESTROYED,     // any widget: about to be freed (arg NULL); children first, after the proc's
                      // UI_MSG_DESTROY; w may only be identified, no calls on it
    UI_EVENT_WIDGET = 100,
    UI_CLICKED = UI_EVENT_WIDGET,   // button: pressed and released over it (arg NULL)
    UI_CHANGED,       // a widget's state or contents changed by the user (list, tree, tabs...)
    UI_ACTIVATE,      // Enter in a text field, list or tree; a double-click on a row (arg NULL)
    UI_TERM_INPUT,    // terminal (ui_term.h): bytes for the program (arg: ui_term_data *)
    UI_TERM_RESIZED,  // terminal: rows or columns changed (read ui_term_size; arg NULL)
    UI_TERM_TITLE,    // terminal: the program set a title (arg: const char *, UTF-8)
    UI_TERM_BELL,     // terminal: BEL (arg NULL)
    UI_LINK,          // Markdown view (ui_view.h): a link was followed (arg: const ui_view_link *: target as written, mods, button)
    UI_IMAGE,         // Markdown view: an image is wanted (arg: const ui_view_image_req *)
    UI_EXPAND,        // tree: a node with no children is opening: add them now (arg: ui_tree_node *)
    UI_COLLAPSE,      // tree: the user closed a node; its children may be removed (arg: ui_tree_node *)
    UI_DRAG_BEGIN,    // source: the user started dragging selected rows (arg: ui_drag *); see "Drag and drop"
    UI_DRAG_OVER,     // target: the pointer moved over it during a drag (arg: ui_drag *)
    UI_DROP,          // target: released over it with an effect other than NONE (arg: ui_drag *)
    UI_DRAG_END,      // source: the drag is over, dropped or not (arg: ui_drag *)
    UI_HEX_CURSOR,    // hex view: the user moved the cursor or selection, or switched pane (arg NULL)
    UI_CODE_CURSOR,   // code editor (ui_code.h): the user moved the cursor or selection (arg NULL)
    UI_CODE_FIND,     // code editor: Ctrl+F, show a find dialog (arg NULL)
    UI_CODE_REPLACE,  // code editor: Ctrl+H, show a replace dialog (arg NULL)
    UI_CODE_VI_STATUS,  // code editor, vi mode: mode, command line or message changed (arg: const ui_code_vi_info *)
    UI_CODE_COMMAND,  // code editor, vi mode: a ':' command for the program (arg: const char *, without the ':')
    UI_TAB_CLOSE,     // tab strip: the user asked to close a tab (arg: int *, its index); the program removes it
    UI_SPLIT_LAYOUT,  // split: the panes' sizes changed (arg NULL); lay out the panes' children
    UI_AREA_CURSOR,   // text area: the user moved the cursor or the selection (arg NULL)
    UI_FIND,          // find dialog: a button asked for a search (arg: ui_find_req *)
    UI_CODE_CTRL_CLICK,  // code editor: Ctrl+click (arg: const ui_code_pos *, the clicked position)
    UI_TERM_CLICK,    // terminal: Ctrl+click (arg: const ui_term_click *, the clicked row's text)
    UI_FORM,          // document view (ui_view.h): an HTML form was submitted (arg: const ui_view_submit *)
    UI_LIST_HEADER,   // list with columns: a header cell was clicked (arg: the column index, (void *)(intptr_t)); see ui_list_set_sort
    UI_LOADED,        // document view (ui_view.h): a page asked with ui_view_load_* is shown, or failed (arg: int *, 0 or an errno; the old page stays on an error)
    UI_IMAGE_DONE,    // document view (ui_view.h): a picture given with ui_view_set_image_data is shown or failed (arg: const ui_view_image_done *)
};

typedef void (*ui_cb)(ui_widget *w, int event, void *arg, void *user);
// One callback per (widget, event): sets or replaces it; cb NULL removes it.
int ui_on(ui_widget *w, int event, ui_cb cb, void *user);
// For procs: call the program's callback for event, if one is set. 1 when
// one ran, 0 when none (a proc can then do something else with the event,
// like the text field's Enter), -1 for a bad widget.
int ui_emit(ui_widget *w, int event, void *arg);

// ---- Messages to procs -----------------------------------------------------

enum {
    UI_MSG_CREATE = 1,   // arg NULL
    UI_MSG_DESTROY,      // arg NULL; the widget is freed after it
    UI_MSG_PAINT,        // ui_paint *
    UI_MSG_MOUSE_DOWN,   // ui_mouse *
    UI_MSG_MOUSE_UP,     // ui_mouse * (inside: released over the widget)
    UI_MSG_MOUSE_MOVE,   // ui_mouse * (buttons held)
    UI_MSG_WHEEL,        // ui_mouse * (wheel); bubbles to parents until handled
    UI_MSG_ENTER,        // arg NULL: the pointer came over the widget
    UI_MSG_LEAVE,        // arg NULL
    UI_MSG_KEY_DOWN,     // ui_key *; unhandled keys bubble to parents, then the window
    UI_MSG_KEY_UP,       // ui_key *
    UI_MSG_CHAR,         // ui_key *: after a KEY_DOWN nobody handled, when it has a character
    UI_MSG_FOCUS_IN,     // arg NULL
    UI_MSG_FOCUS_OUT,    // arg NULL
    UI_MSG_RESIZE,       // ui_size *: the new size (ui_widget_move)
    UI_MSG_ENABLE,       // bool *: enabled now, itself and through its parents
    UI_MSG_THEME,        // arg NULL: the colors changed
    UI_MSG_DEFAULT_KEY,  // ui_key *: Enter or Esc for the window's default or cancel widget
    UI_MSG_SET_TEXT,     // ui_set_text *: ui_default_proc stores the text, refits, repaints
                         // (a proc that refuses sets error, returns 1, skips the default)
    UI_MSG_FIT,          // ui_size * (in: the size now; out: the size the text wants)
    UI_MSG_TAB_STOP,     // arg NULL: may Tab (or Shift+Tab) land on w? 1 yes (the default), 0 skip
    UI_MSG_CONTEXT,      // ui_context *: a context menu asked for; bubbles to parents until
                         // handled (ui_default_proc: UI_CONTEXT when a callback is set)
    UI_MSG_EDIT,         // ui_edit_cmd *: cut, copy, paste or select all (ui_widget_edit):
                         // 1 done, 0 not applicable (ui_default_proc), -1 failed (errno)
    UI_MSG_MENU,         // int *: an item of a popup menu this widget opened was picked;
                         // 1 the proc took it, 0 (ui_default_proc) the program's UI_MENU gets it
    UI_MSG_CAN_EDIT,     // ui_edit_cmd *: return 1 if the command applies now, else 0
                         // (ui_widget_can_edit; ui_default_proc: 0)
};

typedef struct {
    int x, y, w, h;      // the area to paint, in the widget's coordinates
} ui_paint;

#define UI_MOD_SHIFT 0x01
#define UI_MOD_CTRL 0x02
#define UI_MOD_ALT 0x04
#define UI_MOD_SUPER 0x08

#define UI_BUTTON_LEFT 0
#define UI_BUTTON_RIGHT 1
#define UI_BUTTON_MIDDLE 2

typedef struct {
    int x, y;            // pointer, in the widget's coordinates
    int button;          // DOWN, UP: UI_BUTTON_*
    unsigned buttons;    // MOVE: held, bit n = button n
    unsigned mods;       // UI_MOD_*
    bool inside;         // UP: released over the widget
    bool double_click;   // DOWN: the second press of a double click
    int wheel;           // WHEEL: +1 up, -1 down
} ui_mouse;

typedef struct {
    int hid;             // USB HID key code
    unsigned mods;       // UI_MOD_*
    uint32_t ch;         // the Unicode character (0: none)
    char utf8[5];        // ch as UTF-8, NUL-ended
} ui_key;

typedef struct {
    int w, h;
} ui_size;

// UI_MSG_CONTEXT and UI_CONTEXT (task 9.2.9): where the menu goes, in the
// widget's coordinates (a proc may change it before passing it on).
typedef struct {
    int x, y;            // the pointer; from the keyboard, (0, the widget's height)
    bool keyboard;       // Shift+F10 or the Menu key, on the focused widget
} ui_context;

typedef struct {
    const char *text;    // valid UTF-8
    int error;           // out: an errno value to refuse the text
} ui_set_text;

// ---- Drawing, for procs, during UI_MSG_PAINT only --------------------------
// Widget coordinates; colors are palette indices 0-15; 0, or -1 and errno.

int ui_draw_rect(ui_widget *w, int x, int y, int width, int height, int color, bool fill);
int ui_draw_line(ui_widget *w, int x1, int y1, int x2, int y2, int color);
// A circle of radius r around (cx, cy).
int ui_draw_circle(ui_widget *w, int cx, int cy, int r, int color, bool fill);
// One line of UTF-8 in w's font; bg -1: transparent.
int ui_draw_text(ui_widget *w, int x, int y, const char *utf8, int fg, int bg);
// Light top and left, dark bottom and right (swapped when sunken).
int ui_draw_bevel(ui_widget *w, int x, int y, int width, int height, bool sunken);
// A dotted rectangle in the FOCUS color.
int ui_draw_focus(ui_widget *w, int x, int y, int width, int height);
// Narrow drawing to this rectangle, cut by the widget's own clip, until the
// next call or the end of this UI_MSG_PAINT. Width or height 0: nothing is
// drawn.
int ui_draw_clip(ui_widget *w, int x, int y, int width, int height);
// The image in a card slot (wm_image_alloc, wm_upload).
int ui_draw_image(ui_widget *w, int x, int y, int slot);
// Pixels of utf8 in w's font (a fixed-width cell per character); -1 for a
// bad widget.
int ui_text_width(ui_widget *w, const char *utf8);
int ui_font_height(ui_widget *w);

// ---- Theme -----------------------------------------------------------------

// Color roles: the WM's (wm_color_role), same numbers.
enum {
    UI_COLOR_FACE = WM_COLOR_FACE,
    UI_COLOR_TEXT = WM_COLOR_TEXT,
    UI_COLOR_TEXT_DISABLED = WM_COLOR_TEXT_DISABLED,
    UI_COLOR_EDGE = WM_COLOR_EDGE,
    UI_COLOR_BEVEL_LIGHT = WM_COLOR_BEVEL_LIGHT,
    UI_COLOR_BEVEL_DARK = WM_COLOR_BEVEL_DARK,
    UI_COLOR_FIELD = WM_COLOR_FIELD,
    UI_COLOR_FIELD_TEXT = WM_COLOR_FIELD_TEXT,
    UI_COLOR_HIGHLIGHT = WM_COLOR_HIGHLIGHT,
    UI_COLOR_HIGHLIGHT_TEXT = WM_COLOR_HIGHLIGHT_TEXT,
    UI_COLOR_FOCUS = WM_COLOR_FOCUS,
    UI_COLOR_COUNT = WM_COLOR_COUNT,
};

// A role's palette index 0-15; -1 and EINVAL for an unknown role.
int ui_color(int role);

// ---- Context menus (task 9.2.9) ---------------------------------------------

// A right press sends UI_MSG_MOUSE_DOWN and then UI_MSG_CONTEXT (the
// pointer's position) to the widget under the pointer; Shift+F10 or the
// Menu key send UI_MSG_CONTEXT (keyboard true, at the widget's bottom-left)
// to the focused widget, or the window. A disabled widget passes it to its
// first enabled parent. Unhandled, it bubbles to the parents and the
// window, the point converted to each; the first with a UI_CONTEXT
// callback gets it, typically to call ui_popup_menu.
//
// A popup menu drawn and run by the WM (its look and keys are the menu
// bar's) with items (wm_menu_item, no titles: depth 0 an item, 1 an item of
// a submenu; shortcuts are shown, not bound), its top-left at x, y in w's
// coordinates. Then, on w: UI_MENU (arg: int *, the item's id, as the
// window's menu bar) when an item is picked, and always UI_MENU_CLOSED
// after it (none when w was destroyed meanwhile). One at a time: a new one
// closes the open one (its widget gets UI_MENU_CLOSED). A set the WM
// refuses comes back as a logged line, no callback. 0, or -1 and errno
// (EINVAL: no items, a bad widget; EMSGSIZE: too many for one message).
// The pick goes to w's proc first (UI_MSG_MENU); UI_MENU follows only when
// the proc leaves it (returns 0): the text field and area take the picks of
// their own built-in menu.
int ui_popup_menu(ui_widget *w, int x, int y, const wm_menu_item *items, size_t n);

// ---- Clipboard (task 9.2.13) -------------------------------------------------

// The window manager's clipboard as text (wm_clip_set / wm_clip_get): it
// outlives the program that set it, up to 64 KB. Set it to n bytes of
// UTF-8 (n 0 empties it): 0, or -1 and errno (EFBIG: over 65536 bytes;
// EILSEQ: not UTF-8).
int ui_clip_set_text(const char *utf8, size_t n);
// The clipboard's text, malloc'd (the caller frees): "" when it is empty or
// holds something else than text; NULL and errno on error.
char *ui_clip_text(void);

// Editing commands (UI_MSG_EDIT). The text field and area know them: keys
// Ctrl+X / Shift+Del (cut), Ctrl+C / Ctrl+Ins (copy), Ctrl+V / Shift+Ins
// (paste), Ctrl+A (select all), and a built-in right-click menu with the
// same (a UI_CONTEXT callback on the widget replaces it). Cut and copy need
// a selection; a password field doesn't give its text (no cut or copy), a
// read-only area takes none (no cut or paste). A paste replaces the
// selection with what fits the length limit (cut at a whole code point),
// one UI_CHANGED; the field turns each line break into a space, the area
// keeps them as '\n' and tabs; other control characters are dropped.
// Undo: the field and area keep a history (Ctrl+Z or Alt+Backspace undo, Ctrl+Y
// redoes; UI_CHANGED like any edit). A run of typing is one step (a blank typed
// after a non-blank starts the next), so is a run of deleting in one place;
// a paste, a cut, or typing over a selection is a step of its own, and a
// cursor move ends a run. Undo puts back the text and the selection as they
// were before the step. ui_widget_set_text, ui_area_append and a cut by a
// lower length limit clear it; it holds up to 32 KB of text (oldest steps go
// first); a password field keeps none.
typedef enum { UI_EDIT_CUT, UI_EDIT_COPY, UI_EDIT_PASTE, UI_EDIT_SELECT_ALL,
               UI_EDIT_UNDO, UI_EDIT_REDO } ui_edit_cmd;
// Send UI_MSG_EDIT to w (for a program's Edit menu, with ui_window_focused):
// 1 done, 0 not applicable (no selection, read-only, password, another kind
// of widget), -1 and errno (EINVAL: a bad widget or command; the clipboard's
// errors, logged).
int ui_widget_edit(ui_widget *w, ui_edit_cmd cmd);
// Whether cmd would do something on w now (for an Edit menu's greying): 1
// yes, 0 no (nothing to undo, no selection, read-only, another kind of
// widget), -1 and errno (EINVAL: a bad widget or command). Paste: 1 when w
// takes text (the clipboard isn't asked: it may be empty).
int ui_widget_can_edit(ui_widget *w, ui_edit_cmd cmd);

// ---- Label (task 9.2.2) ----------------------------------------------------

// Static text: lines split on \n, no word wrap, text past the width is
// clipped. Not focusable; mouse and keys pass to the parent. A width or
// height of 0 fits the text (see ui_widget_set_text). Color: TEXT, or
// TEXT_DISABLED when the label is disabled.
ui_widget *ui_label_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
#define UI_ALIGN_LEFT 0
#define UI_ALIGN_CENTER 1
#define UI_ALIGN_RIGHT 2
int ui_label_set_align(ui_widget *w, int align);   // EINVAL for another value

// ---- Button (task 9.2.3) ---------------------------------------------------

// A push button. Event UI_CLICKED (arg NULL) when pressed and released over
// it with the left button, with Space, with Enter while focused, or when it
// is the window's default (Enter) or cancel (Esc) widget. A width or
// height of 0 fits the text.
ui_widget *ui_button_new(ui_widget *parent, int x, int y, int w, int h, const char *text);

// ---- Check box and radio button (task 9.2.4) --------------------------------

// A check box: two states. UI_CHANGED (arg NULL) when the user toggles it
// (mouse, or Space); ui_check_set is silent. A width or height of 0 fits
// the text (one line).
ui_widget *ui_check_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int ui_check_set(ui_widget *w, bool on);
bool ui_check_get(ui_widget *w);   // false with errno EINVAL for another kind of widget

// A radio button. The radios sharing a parent form one group: at most one
// is selected, the group is one Tab stop (the selected radio, or the first
// when none is) and the arrow keys move the selection. A new radio is not
// selected. UI_CHANGED (arg NULL) on the radio the user selected, by mouse,
// Space or arrows; ui_radio_set is silent.
ui_widget *ui_radio_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
// Select w and clear the rest of its group.
int ui_radio_set(ui_widget *w);
bool ui_radio_get(ui_widget *w);   // false with errno EINVAL for another kind of widget
// The selected radio among parent's children; NULL when none (errno 0), or
// -- with errno set -- for a bad parent.
ui_widget *ui_radio_selected(ui_widget *parent);

// ---- Text field (task 9.2.5) ---------------------------------------------------

// A single-line text field: cursor, selection (Shift+arrows, mouse drag,
// Ctrl+A), Ctrl+arrows by word, a blinking cursor. A double-click selects
// the word under the pointer (or the run of blanks or punctuation; a
// password field: all of it); a drag that follows extends by whole words.
// The text is UTF-8
// (ui_widget_set_text / ui_widget_text); ui_widget_set_text puts the cursor
// at the end and never calls the program's callbacks. UI_CHANGED (arg NULL)
// after each edit by the user; UI_ACTIVATE (arg NULL) on Enter: with a
// callback set, Enter stops there, otherwise it goes on to the window's
// default widget. A width 0 fits 20 cells, a height 0 one line (+ 6 px).
ui_widget *ui_field_new(ui_widget *parent, int x, int y, int w, int h);
// Show one '*' per code point (no copying out, word moves jump to the ends).
int ui_field_set_password(ui_widget *w, bool on);
// The limit in bytes of UTF-8 (default 255; 0: none). Text longer than it
// is cut at a whole code point; ui_widget_set_text beyond it fails with EINVAL.
int ui_field_set_max_length(ui_widget *w, size_t bytes);
// Select the bytes start..end (clamped, moved back to code point starts);
// the cursor goes to end.
int ui_field_select(ui_widget *w, size_t start, size_t end);
// The selection, start == end when there is none; either pointer may be NULL.
int ui_field_selection(ui_widget *w, size_t *start, size_t *end);

// ---- Text area (task 9.2.11) ---------------------------------------------------

// A multi-line text area: the text field's keys and mouse (double-click
// included; a line break is never part of the word), over rows.
// Word wrap (a long word breaks at the edge) unless UI_AREA_NOWRAP; a
// vertical scrollbar (and with NOWRAP a horizontal one) shows only when
// needed. '\t' is drawn to the next multiple of 8 cells; '\r' is dropped
// from text that comes in. Keys: arrows (Ctrl+Left/Right by word), Up/Down
// and Home/End by row on screen, PgUp/PgDn, Ctrl+Home/End, Shift extends,
// Ctrl+A, Backspace/Delete (Ctrl: a word), Enter inserts '\n', Tab inserts
// '\t', Ctrl+Tab and Ctrl+Shift+Tab move the focus. Ctrl+Enter emits
// UI_ACTIVATE (arg NULL); with no callback it goes on to the window's
// default widget. UI_CHANGED (arg NULL) after each edit by the user; the
// program's calls never emit. ui_widget_set_text puts the cursor at 0 and
// the view at the top. A width of 0 fits 40 cells and the scrollbar, a
// height of 0 fits 6 rows.
#define UI_AREA_NOWRAP 0x01
ui_widget *ui_area_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// Read-only: no typing; Tab moves the focus and Enter acts as Ctrl+Enter.
// The program can still set and append.
int ui_area_set_readonly(ui_widget *w, bool on);
// Draws the area with a text theme (ui_theme.h): background, text and selection colors, font,
// margin (the space between the edge and the text) and spacing (extra px under every row).
// Bold and italic do not apply (plain text). A disabled area keeps its disabled colors. The
// area copies the theme; a font that fails to load falls back to font 0 (logged). NULL: the
// ui_color roles again. 0, or -1 and errno EINVAL (not a text area).
int ui_area_set_theme(ui_widget *w, const ui_text_theme *t);
// The limit in bytes of UTF-8 (default 16384; 0: none). Lowering it cuts
// the end at a whole code point; ui_widget_set_text beyond it: EINVAL;
// typing beyond it is refused (nothing changes, no UI_CHANGED).
int ui_area_set_max_length(ui_widget *w, size_t bytes);
// Add utf8 at the end. Past the limit, whole lines go from the start (an
// append longer than the limit alone keeps its tail, from a line start if
// one fits). The cursor and selection keep their text (moved to 0 if
// theirs went). If the last row was visible, the view goes to the end.
// EINVAL for invalid UTF-8; ENOMEM.
int ui_area_append(ui_widget *w, const char *utf8);
// As ui_field_select / ui_field_selection; select scrolls to show the cursor.
int ui_area_select(ui_widget *w, size_t start, size_t end);
int ui_area_selection(ui_widget *w, size_t *start, size_t *end);
// Replace bytes [start, end) with utf8 (both clamped to the text and moved
// back to a code point start; start > end: EINVAL), one undo step; the
// cursor goes after the new text and the view follows it. Silent: no
// UI_CHANGED. -1 and errno: EINVAL (invalid UTF-8), EFBIG (past the length
// limit: nothing changes), ENOMEM.
int ui_area_replace(ui_widget *w, size_t start, size_t end, const char *utf8);
// Word wrap on or off (what UI_AREA_NOWRAP sets at creation). The cursor
// and selection stay; the view follows the cursor.
int ui_area_set_wrap(ui_widget *w, bool on);
// UI_AREA_CURSOR (arg NULL): after a key or the mouse changed the cursor or the
// selection (typing and undo too), once per action; the program's own calls
// never emit it. Read the place with ui_area_selection.

// ---- Hex view (task 9.16) ---------------------------------------------------

// Bytes as rows of 16: "%08X:" offset, two groups of 8 hex bytes, the ASCII
// column between '|' (0x20-0x7E, others '.'). The widget owns a copy of
// the data. One cursor, a position 0..length (length = past the last byte,
// drawn as an empty cell), in the hex or the ASCII pane (Tab switches; the
// other pane outlines the cursor's byte). Keys: arrows, PgUp/PgDn,
// Home/End (row), Ctrl+Home/End (data); Shift extends the selection;
// Ctrl+A, Ctrl+C / Ctrl+Ins (Copy); Ctrl+Tab and Ctrl+Shift+Tab move the
// focus. Mouse: a click puts the cursor in the clicked pane, a drag selects
// (both end bytes included), the wheel scrolls 3 rows; the right button
// opens a Copy / Select All menu (a UI_CONTEXT callback replaces it).
// Copy: the hex pane gives "7F 45 4C", the ASCII pane the ASCII column's
// characters. Selection and cursor show only while the widget has the focus.
// UI_HEX_CURSOR (arg NULL) when the user moves the cursor or the selection
// or switches pane; the program's calls never emit. A width of 0 fits a row
// (79 cells) and the scrollbar, a height of 0 fits 8 rows; a narrower widget
// clips the right part. The scrollbar shows when the rows (the end position
// counts: 128 bytes are 9 rows) don't fit.
ui_widget *ui_hex_new(ui_widget *parent, int x, int y, int w, int h);
// Replace the data with a copy of n bytes (bytes may be NULL when n is 0):
// cursor and view to 0, no selection, the hex pane. -1 and errno (EINVAL:
// not a hex view; EFBIG: over the limit; ENOMEM).
int ui_hex_set_data(ui_widget *w, const void *bytes, size_t n);
// The data, borrowed (valid until the next change), never NULL for a hex
// view (a 0-length one gives a pointer to nothing); *n its length. NULL and
// errno EINVAL for another widget.
const uint8_t *ui_hex_data(ui_widget *w, size_t *n);
// The limit in bytes (default 0: none). Lower than the length: EINVAL.
int ui_hex_set_max_length(ui_widget *w, size_t bytes);
// The offset the first byte shows in the offset column (default 0). Only the
// column changes: the cursor, the selection and every ui_hex_* position stay
// 0-based. Kept by ui_hex_set_data. -1 and EINVAL for another widget.
int ui_hex_set_base(ui_widget *w, size_t base);
// Select start..end (clamped to 0..length); the cursor goes to end, the
// view scrolls to show it. start == end: no selection.
int ui_hex_select(ui_widget *w, size_t start, size_t end);
// The selection as set: *start the anchor, *end the cursor (not ordered);
// start == end when there is none. Either pointer may be NULL.
int ui_hex_selection(ui_widget *w, size_t *start, size_t *end);
// Editing. Overwrite mode (default): typing replaces the byte at the cursor
// and the cursor moves on; at the end of the data it appends. Insert mode:
// typing inserts. Hex pane: two digits make a byte (the first sets the high
// nibble, the cursor shows the low one until the second or a move; in
// insert mode the first digit inserts D0 for "D"); other characters are
// ignored. ASCII pane: a printable character writes its byte. Keys: Ins
// toggles the mode (UI_HEX_CURSOR follows); Backspace and Delete delete in
// insert mode (the selection whole), Backspace moves left in overwrite; Cut
// (insert mode, with a selection), Paste (the hex pane parses digit pairs
// with blanks between, anything else is refused: ui_widget_edit returns 0;
// the ASCII pane takes the text's bytes; overwrite mode writes from the
// selection start or cursor and stops at the end of the data), Undo
// (Ctrl+Z, Alt+Backspace) and Redo (Ctrl+Y). Every user edit emits one
// UI_CHANGED (arg NULL); the program's calls (ui_hex_set_data,
// ui_hex_replace) never do. The undo history holds up to 32 KB of bytes and
// is cleared by ui_hex_set_data; a run of typing is one step.
// Insert mode (default off). -1 and errno EINVAL for another widget.
int ui_hex_set_insert(ui_widget *w, bool on);
bool ui_hex_insert(ui_widget *w);   // false and EINVAL for another widget
// Read-only: no typing, cut, paste, delete or undo; the cursor and Copy work.
int ui_hex_set_readonly(ui_widget *w, bool on);
// Replace the bytes start..end (ordered, clamped) with n bytes (NULL when n
// is 0), whatever the mode: one undo step, silent. The cursor goes after the
// new bytes, no selection. -1 and errno (EINVAL; EFBIG: the result would
// pass the limit, nothing changes; ENOMEM).
int ui_hex_replace(ui_widget *w, size_t start, size_t end, const void *bytes, size_t n);

// ---- Scrollbar (task 9.2.6) --------------------------------------------------

// A scrollbar with arrow buttons, a trough and a thumb. The model is
// Win32's: min, max, page and value; the value runs from min to max - page
// and the thumb's length is page / (max - min) of the trough. Mouse only,
// not focusable (the widget that owns it handles the keys). UI_CHANGED (arg
// NULL) on every change by the user, each step of a thumb drag included;
// the calls below are silent. A size of 0 in the thickness (w for a
// vertical bar, h for a horizontal one) is UI_SCROLL_SIZE; 0 in the length
// is EINVAL. A new scrollbar is 0, 100, 10, value 0, step 1.
#define UI_SCROLL_SIZE 16
ui_widget *ui_scroll_new(ui_widget *parent, int x, int y, int w, int h, bool vertical);
// EINVAL: max < min or page < 0. The value is clamped to
// [min, max(min, max - page)].
int ui_scroll_set(ui_widget *w, int min, int max, int page, int value);
int ui_scroll_set_value(ui_widget *w, int value);   // clamped
int ui_scroll_value(ui_widget *w);                  // 0 and EINVAL for another kind of widget
// The arrow buttons' and the wheel's step (the wheel moves 3); EINVAL below 1.
int ui_scroll_set_step(ui_widget *w, int step);

// ---- List box (task 9.2.7) -----------------------------------------------------

// A list of one-line rows (UTF-8 text and an intptr_t value each; the list
// keeps copies of the text), with a vertical scrollbar that shows only when
// the rows don't fit. Focusable. Keys: Up, Down, PgUp, PgDn, Home, End move
// the current row (the one with the dotted focus rectangle) and select it;
// Enter or a double-click on a row (without Shift or Ctrl) emits
// UI_ACTIVATE (with no callback it goes on to the window's default
// widget); the wheel scrolls 3 rows without touching the selection.
// With UI_LIST_MULTI the selection is "extended": a click selects one row,
// Ctrl+click toggles a row, Shift+click selects a range from the anchor (the
// last row clicked without Shift); Shift+arrows extend, Ctrl+arrows move the
// current row only, Space selects it and Ctrl+Space toggles it. A drag moves
// the current row with the pointer, and scrolls past the edges.
// UI_CHANGED (arg NULL): the user changed the selection, once per action.
// The program's calls never emit. A width of 0 fits 20 cells and the
// scrollbar, a height of 0 fits 8 rows. A bad index: EINVAL, logged.
#define UI_LIST_MULTI 0x01
ui_widget *ui_list_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// The row's index, or -1 and errno. insert: index == count appends.
int ui_list_add(ui_widget *w, const char *utf8, intptr_t data);
int ui_list_insert(ui_widget *w, int index, const char *utf8, intptr_t data);
// Removing a row shifts the selection and the current row with the rest.
int ui_list_remove(ui_widget *w, int index);
int ui_list_clear(ui_widget *w);
int ui_list_count(ui_widget *w);
const char *ui_list_text(ui_widget *w, int index);   // NULL and EINVAL out of range
intptr_t ui_list_data(ui_widget *w, int index);      // 0 and EINVAL out of range
int ui_list_set_text(ui_widget *w, int index, const char *utf8);
int ui_list_set_data(ui_widget *w, int index, intptr_t data);
int ui_list_selected(ui_widget *w);                  // the first selected row, -1: none
bool ui_list_is_selected(ui_widget *w, int index);
// Single mode: on selects the row (and makes it current) and clears the
// others. Multi mode: sets that row only.
int ui_list_select(ui_widget *w, int index, bool on);
int ui_list_select_none(ui_widget *w);
int ui_list_current(ui_widget *w);                   // the keyboard cursor, -1: empty
// Scroll so that the row is visible (as little as needed).
int ui_list_show(ui_widget *w, int index);

// ---- Drag and drop (task 9.9a) ---------------------------------------------
// Inside one window; the library tracks the gesture and the target, the
// payload stays with the program (it knows its own selection). A drag starts
// when the user presses on an already selected row (no Ctrl or Shift) of a
// list box that has a UI_DRAG_BEGIN callback and moves 4 px or more. The
// callback sets d->accept = true to start it; otherwise the drag selects
// rows as it always did. While it lasts, each move sends UI_DRAG_OVER to the
// widget under the pointer (or its nearest parent with that callback), which
// sets d->effect (UI_DROP_NONE comes in). A release over a target whose last
// effect isn't NONE sends it UI_DROP, then the source gets UI_DRAG_END (also
// when the drag is cancelled by Esc, or released over no target: effect
// NONE). A widget that was left gets no message: clear its drop row when the
// next UI_DRAG_OVER goes to another widget, and on UI_DRAG_END. A source
// destroyed during the drag gets no UI_DRAG_END; one hidden or disabled gets
// UI_DRAG_END with NONE. Near a list's top or bottom
// edge (within one row) the list or tree scrolls one row per 100 ms.
typedef enum { UI_DROP_NONE, UI_DROP_COPY, UI_DROP_MOVE } ui_drop_effect;
typedef struct {
    ui_widget *source;      // the widget the drag started on
    int x, y;               // the pointer, in the receiving widget's coordinates
    unsigned mods;          // UI_MOD_* held now
    bool accept;            // UI_DRAG_BEGIN: set by the source's callback
    ui_drop_effect effect;  // UI_DRAG_OVER: set by the target's callback; UI_DROP and UI_DRAG_END: the result
} ui_drag;
// The row at x, y (widget coordinates), -1 over no row, the scrollbar or a bad widget.
int ui_list_row_at(ui_widget *w, int x, int y);
// Icons and columns (16.38). Icons: one size for every row (both 0 for none, else 1-64),
// a row's image slot set by ui_list_set_icon (-1: none, else 0-1023; the program owns and
// uploads the slots, as for ui_draw_image). The icon is drawn before the text, vertically
// centered; rows grow to the icon's height when taller than the font. The icon stays with
// its row through insert and remove. Columns: with at least one the list shows a header row
// (fixed above the scrolling rows; a click on a cell sends UI_LIST_HEADER) and each row's text is split on '\t' into
// the columns' cells (missing cells empty, extra ignored, long ones cut). width is in pixels,
// 0: takes what the fixed columns leave (at most one); align is UI_ALIGN_*. n = 0 removes the
// columns. The titles are copied. Each call returns 0, or -1 with errno EINVAL (not a list
// box, a drop-down's list included; a value out of range) or ENOMEM (nothing changed).
#define UI_LIST_MAX_COLUMNS 16
typedef struct {
    const char *title;
    int width;
    int align;
} ui_list_column;
int ui_list_set_icon_size(ui_widget *w, int icon_w, int icon_h);
int ui_list_set_icon(ui_widget *w, int index, int slot);
int ui_list_set_columns(ui_widget *w, const ui_list_column *cols, int n);
// Show column col's sort arrow (pointing down when descending, up when ascending); col -1
// shows none. The list never sorts: the program handles UI_LIST_HEADER, orders its rows and
// calls this. 0, or -1 with errno EINVAL (not a list with columns, col out of range). Columns
// set again drop an arrow past the new count.
int ui_list_set_sort(ui_widget *w, int col, bool descending);
// Outline a row as the drop target (a 1 px rectangle in the selection color,
// apart from the selection); -1 clears it. EINVAL for a row out of range or a
// widget that isn't a list box. Cleared by ui_list_clear and when the row is removed.
int ui_list_set_drop_row(ui_widget *w, int index);

// ---- Drop-down (task 9.2.8) ----------------------------------------------------

// A box showing the chosen item and an arrow; it opens a list in a popup
// window to pick from. List only (no typing). Closed and focused, Up, Down,
// Home and End pick another item without opening; Alt+Down, F4 and Space
// open it. Open: Up, Down, PgUp, PgDn, Home and End move the highlight,
// Enter, Alt+Up and F4 pick it, Esc closes with no change, Tab closes and
// moves the focus; a click on a row picks it, and so does pressing on the
// box, dragging and releasing over a row. The items and the selection are
// the ui_list_* calls' (add, insert, remove, clear, count, text, data,
// set_text, set_data, selected, is_selected, select, select_none; current
// is the selection and show does nothing; no UI_LIST_MULTI): ui_list_select(w, i, false)
// on the selected item leaves none selected. UI_CHANGED (arg NULL): the user
// picked another item; the program's calls are silent. ui_widget_set_text
// is refused (EINVAL): the text shown is the selected item's. A width of 0
// fits the widest item (at least 10 cells) and the arrow, a height of 0 one
// line plus 6 px; both follow the items while automatic.
ui_widget *ui_dropdown_new(ui_widget *parent, int x, int y, int w, int h);
// The most rows the open list shows, 1-32 (default 8; a scrollbar past
// that). EINVAL outside the range.
int ui_dropdown_set_rows(ui_widget *w, int rows);
// Open or close the list from the program (silent). A drop-down with no
// items stays closed; EINVAL when it is disabled or hidden.
int ui_dropdown_open(ui_widget *w, bool open);
bool ui_dropdown_is_open(ui_widget *w);

// ---- Color drop-down and swatch (task 9.3c1) --------------------------------

// A drop-down (every ui_list_* / ui_dropdown_* call works on it) of the 16
// palette colors, items "N Name" (data = N), plus "none" (data -1) first when
// allow_none; 8 rows open. w 0: fits.
ui_widget *ui_color_dropdown_new(ui_widget *parent, int x, int y, int w, bool allow_none);
// The selected color 0-15, -1 none, -2 nothing selected; -2 and EINVAL for
// anything but a color drop-down.
int ui_color_dropdown_color(ui_widget *dd);
// Select color (silent); -1 selects "none" (EINVAL without it); -2 selects
// nothing. EINVAL for anything but a color drop-down or another value.
int ui_color_dropdown_select(ui_widget *dd, int color);
// A beveled box filled with a palette color; -1: "none" (face, crossed out),
// -2: empty (the default).
ui_widget *ui_swatch_new(ui_widget *parent, int x, int y, int w, int h);
int ui_swatch_set(ui_widget *s, int color);   // EINVAL outside -2..15 or not a swatch

// ---- Tree view (task 9.2.17) ----------------------------------------------------

// A tree of one-line nodes (UTF-8 text and an intptr_t value each; the tree
// keeps copies of the text), drawn as rows indented 16 px per level, with
// dotted lines joining each node to its parent (also at the top level), a
// [+]/[-] box in front of a node that has children or is expandable, and a
// vertical scrollbar that shows only when the rows don't fit. Rows wider
// than the widget are cut. Single selection. Focusable. A node is named by
// its pointer, valid until it (or an ancestor) is removed; every call takes
// the tree first, and a node of another tree (or a removed one) is EINVAL,
// logged.
// Keys: Up, Down, PgUp, PgDn, Home, End move the selection over the visible
// rows; Right opens a closed node, then goes to its first child; Left
// closes an open node, else goes to its parent; keypad + and - open and
// close; Enter emits UI_ACTIVATE (with no callback it goes on to the
// window's default widget). Mouse: a press on a box opens or closes the
// node; a press on a row selects it; a double-click on a row opens or closes
// it (when it has a box) and emits UI_ACTIVATE; the wheel scrolls 3 rows; a
// right press selects the row, then the context menu (UI_CONTEXT) follows.
// Events: UI_CHANGED (arg NULL): the user changed the selection, also when
// closing a node that held it (the node is then selected). UI_EXPAND (arg:
// the node): an expandable node with no children is opening; the callback
// adds them (lazy loading); with none after it the node becomes a leaf
// (expandable cleared, not opened). UI_COLLAPSE (arg: the node): the user
// closed it; the children stay, and the callback may remove them (keep it
// expandable to be asked again). The program's calls are silent, except
// ui_tree_expand(open) and ui_tree_show, which emit UI_EXPAND for a node
// they open that has no children yet. The callbacks may change the tree,
// even remove the node at hand. A width of 0 fits 20 cells and the
// scrollbar, a height of 0 fits 8 rows.
typedef struct ui_tree_node ui_tree_node;
ui_widget *ui_tree_new(ui_widget *parent, int x, int y, int w, int h);
// parent NULL: the top level. The new node, or NULL and errno (EINVAL: bad
// parent, index or text; ENOMEM). insert: index == child count appends.
ui_tree_node *ui_tree_add(ui_widget *t, ui_tree_node *parent, const char *utf8, intptr_t data);
ui_tree_node *ui_tree_insert(ui_widget *t, ui_tree_node *parent, int index,
                             const char *utf8, intptr_t data);
// Removing the selected node, or one above it, selects its next sibling,
// else the previous, else its parent, else none; silently.
int ui_tree_remove(ui_widget *t, ui_tree_node *n);           // and its subtree
// n NULL: clears the tree. A selection among them moves to n (none: cleared).
int ui_tree_remove_children(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_parent(ui_widget *t, ui_tree_node *n);  // NULL: top level (or errno)
int ui_tree_child_count(ui_widget *t, ui_tree_node *n);       // n NULL: the top level
ui_tree_node *ui_tree_child(ui_widget *t, ui_tree_node *n, int index);  // n NULL: the top level
const char *ui_tree_text(ui_widget *t, ui_tree_node *n);
intptr_t ui_tree_data(ui_widget *t, ui_tree_node *n);         // 0 and EINVAL for a bad node
int ui_tree_set_text(ui_widget *t, ui_tree_node *n, const char *utf8);
int ui_tree_set_data(ui_widget *t, ui_tree_node *n, intptr_t data);
// Icons: one size for the whole tree (both 0: none, the default; else
// 1-64), then a card image slot per node (-1: none, else 0-1023, uploaded
// by the program as for ui_draw_image, and again on UI_LOST: the tree never
// owns a slot). A node without an icon keeps the space, so the text lines
// up. The rows grow to the icon's height when it is taller than the font.
int ui_tree_set_icon_size(ui_widget *t, int icon_w, int icon_h);
int ui_tree_set_icon(ui_widget *t, ui_tree_node *n, int slot);
// Expandable: the node shows a [+] box before it has children (UI_EXPAND fills it).
int ui_tree_set_expandable(ui_widget *t, ui_tree_node *n, bool on);
// Open (UI_EXPAND first when it has no children) or close (a selection
// below moves to n, silently). A node inside a closed one keeps its state
// for when its ancestors open.
int ui_tree_expand(ui_widget *t, ui_tree_node *n, bool open);
bool ui_tree_is_expanded(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_selected(ui_widget *t);                 // NULL: none
// n NULL: none. A node inside a closed one is selected but stays hidden
// (no scrolling, nothing opened): ui_tree_show shows it.
int ui_tree_select(ui_widget *t, ui_tree_node *n);
// Open n's ancestors and scroll so that it is visible.
int ui_tree_show(ui_widget *t, ui_tree_node *n);
// The node whose row is at x, y (widget coordinates; the whole row width
// counts, boxes and indentation included). NULL with errno 0: none (past the
// last row, over the scrollbar or the border); hidden nodes never match.
ui_tree_node *ui_tree_node_at(ui_widget *t, int x, int y);
// Outline n's row (icon and text, 1 px in the selection color) as a drop
// target, apart from the selection; NULL clears it. EINVAL for a node of
// another tree. Cleared when the node is removed or an ancestor is
// collapsed or removed. During a drag a collapsed node that can open opens
// by itself after 1 s under the pointer (UI_EXPAND first, as for the user),
// and the tree scrolls one row per 100 ms near its top or bottom edge.
int ui_tree_set_drop_node(ui_widget *t, ui_tree_node *n);

// ---- Group box (task 9.2.10) -----------------------------------------------

// An etched frame with a caption (the first line of the text; NULL or "":
// none). A real parent: children are placed from its top-left corner (below
// ui_font_height for the caption row), clipped to it, hidden and disabled
// with it; radio buttons inside it form one group. Width and height are
// required (0: EINVAL). Mouse and keys bubble.
ui_widget *ui_group_new(ui_widget *parent, int x, int y, int w, int h, const char *text);

// ---- Image (task 9.2.10) -----------------------------------------------------

// Shows a card image slot the program allocated and uploaded itself
// (wm_image_alloc, wm_upload; upload again on UI_LOST): the widget never
// uploads, frees or checks it. Drawn centered, clipped, no scaling; the
// size of the image (the FVB header's) is needed to center it. slot -1:
// empty; else 0-1023. Width, height and the image size are required (EINVAL
// for 0 widget size, a bad slot or a negative image size). Not drawn
// grayed when disabled. No events: mouse and keys bubble.
ui_widget *ui_image_new(ui_widget *parent, int x, int y, int w, int h, int slot, int img_w,
                        int img_h);
int ui_image_set(ui_widget *w, int slot, int img_w, int img_h);
// A sunken frame, 2 px thick inside the widget (the image is centered in
// what is left).
int ui_image_set_frame(ui_widget *w, bool on);

// ---- Progress bar (task 9.2.10) ----------------------------------------------

// A horizontal bar: range (default 0-100), value (default the minimum),
// solid fill. Width and height are required. No events, not focusable.
ui_widget *ui_progress_new(ui_widget *parent, int x, int y, int w, int h);
// min < max (else EINVAL, nothing changes); the value is clamped.
int ui_progress_set_range(ui_widget *w, int min, int max);
// Clamped to the range; the same value does not repaint.
int ui_progress_set(ui_widget *w, int value);
int ui_progress_value(ui_widget *w);   // -1 and EINVAL for a bad widget
// Show "42%" centered, in two colors across the fill's edge.
int ui_progress_set_text(ui_widget *w, bool on);
// Indeterminate mode: a block bounces back and forth (a 50 ms repeating
// timer runs meanwhile); off shows the value again.
int ui_progress_set_busy(ui_widget *w, bool on);

// ---- Slider (task 11.9a) -----------------------------------------------------

// A horizontal slider: a track and a thumb. Range default 0-100, value the
// minimum, step 1. Focusable. Mouse: a click on the track moves the thumb
// there and a drag follows the pointer; the wheel moves one step (up = more).
// Keys: Left/Right one step, PgDn/PgUp a tenth of the range (at least one
// step), Home/End the ends; other keys (letters, Tab, Esc, Up/Down) bubble to
// the parent. UI_CHANGED (arg NULL) on every change by the user (each drag
// step that changes the value); the calls below are silent. No label: put a
// ui_label next to it. Width and height are required (EINVAL for 0).
ui_widget *ui_slider_new(ui_widget *parent, int x, int y, int w, int h);
// min < max (else EINVAL, nothing changes); the value is clamped.
int ui_slider_set_range(ui_widget *w, int min, int max);
// Clamped to the range; the same value does not repaint.
int ui_slider_set(ui_widget *w, int value);
int ui_slider_value(ui_widget *w);   // -1 and EINVAL for another kind of widget
int ui_slider_set_step(ui_widget *w, int step);   // EINVAL below 1

// ---- Tab strip (task 9.5a) ----------------------------------------------------

// A row of tabs; height from the font (ui_tabs_height). w 0: the parent's width.
// Not focusable: the program switches tabs from its own keys (ui_tabs_select) and
// shows and hides its own pages. When the tabs don't fit, two arrows scroll them.
ui_widget *ui_tabs_new(ui_widget *parent, int x, int y, int w);
int ui_tabs_height(int font);                       // the strip's height for a font (-1 EINVAL)
// Add at the end / insert at index (0..count). The new index, or -1 and errno.
// Adding doesn't select (the first tab added to an empty strip is selected, silently).
int ui_tabs_add(ui_widget *t, const char *utf8, intptr_t data);
int ui_tabs_insert(ui_widget *t, int index, const char *utf8, intptr_t data);
// Removing the selected tab selects the next one, else the previous, silently.
int ui_tabs_remove(ui_widget *t, int index);
int ui_tabs_count(ui_widget *t);
int ui_tabs_selected(ui_widget *t);                 // -1: none (empty strip)
int ui_tabs_select(ui_widget *t, int index);        // silent; scrolls it into view
int ui_tabs_find(ui_widget *t, intptr_t data);      // first index with data, or -1
const char *ui_tabs_text(ui_widget *t, int index);
intptr_t ui_tabs_data(ui_widget *t, int index);
int ui_tabs_set_text(ui_widget *t, int index, const char *utf8);
int ui_tabs_set_modified(ui_widget *t, int index, bool on);   // draws a dot before the text
int ui_tabs_set_closable(ui_widget *t, int index, bool on);   // a x box; default off
// Events: UI_CHANGED (arg NULL) when the user picks a tab (not for a click on the
// selected one); UI_TAB_CLOSE (arg int *: the tab's index) on a click on the x box or
// a middle click on a closable tab: the program decides and calls ui_tabs_remove.
// A bad index: -1 (NULL, 0) and EINVAL.

// ---- Split (task 9.5b) ------------------------------------------------------------

typedef enum { UI_SPLIT_LEFT_RIGHT, UI_SPLIT_TOP_BOTTOM } ui_split_dir;
// Two panes (plain container widgets, ui_split_pane) and a 4-px bar between them that
// the user drags. Each pane's children are placed by the program, from the pane's
// top-left corner, on UI_SPLIT_LAYOUT. The panes start at half each.
ui_widget *ui_split_new(ui_widget *parent, int x, int y, int w, int h, ui_split_dir dir);
ui_widget *ui_split_pane(ui_widget *s, int pane);       // 0 left/top, 1 right/bottom
// Which pane keeps its size when the split is resized (default 0); the other takes the rest.
int ui_split_set_fixed(ui_widget *s, int pane);
// The fixed pane's size in pixels (width or height), clamped to the minimums.
int ui_split_set_size(ui_widget *s, int px);
int ui_split_size(ui_widget *s);                        // after clamping; -1 on error
int ui_split_set_min(ui_widget *s, int min0, int min1);   // default 16 and 16
// Hide a pane: the other fills the split, no bar. Hiding both: EINVAL.
int ui_split_show(ui_widget *s, int pane, bool on);
// Events: UI_SPLIT_LAYOUT (arg NULL) when the panes' sizes changed for any reason (a drag,
// the split moved or resized, set_size, set_min, show); not at creation. UI_CHANGED (arg
// NULL) once when a user drag ends with a new size (to save it). A pane other than 0
// or 1: -1 (NULL) and EINVAL.

// ---- Message box and input box (task 9.2.12b) ----------------------------------

// Message box flags: one button set | one icon | one default.
#define UI_MB_OK            0x000
#define UI_MB_OK_CANCEL     0x001
#define UI_MB_YES_NO        0x002
#define UI_MB_YES_NO_CANCEL 0x003
#define UI_MB_INFO          0x010
#define UI_MB_WARNING       0x020
#define UI_MB_ERROR         0x030
#define UI_MB_QUESTION      0x040
#define UI_MB_DEFAULT2      0x100   // the second button is the default (else the first)
#define UI_MB_DEFAULT3      0x200   // the third

// A message box (a dialog) over owner (NULL: centered on the screen): the
// text (\n breaks lines, long lines wrap at about 2/3 of the screen's
// width), an optional icon and the buttons "OK", "Cancel", "Yes", "No".
// Esc and the close box give UI_ID_CANCEL, or UI_ID_NO with no Cancel
// button (OK alone: UI_ID_OK). cb (may be NULL) is the UI_DIALOG_DONE
// callback. Returns the box (ui_dialog_end closes it), or NULL and errno
// (EINVAL: unknown flags, a default past the last button, NULL or invalid
// text).
ui_window *ui_message_box(ui_window *owner, const char *title, const char *text,
                          unsigned flags, ui_cb cb, void *user);
// Blocking (ui_dialog_run): the result, or -1 and errno.
int ui_message_box_run(ui_window *owner, const char *title, const char *text, unsigned flags);

#define UI_IB_PASSWORD 0x01

// An input box (a dialog): the prompt (wrapped like a message box's text;
// NULL: none), a text field holding initial (NULL: empty) all selected,
// OK (default) and Cancel. Results UI_ID_OK or UI_ID_CANCEL. The field keeps
// the default limit (255 bytes). NULL and errno on failure (EINVAL: unknown
// flags, invalid UTF-8).
ui_window *ui_input_box(ui_window *owner, const char *title, const char *prompt,
                        const char *initial, unsigned flags, ui_cb cb, void *user);
// The box's text, valid until its UI_DIALOG_DONE callback returns (the
// library's copy); NULL and EINVAL for anything but a live input box.
const char *ui_input_box_text(ui_window *box);
// Blocking: with UI_ID_OK copies the text into buf (NUL-ended; the field's
// limit is size - 1 bytes, so nothing is cut); buf is untouched otherwise.
// -1 and errno on failure (EINVAL: size < 2, or initial longer than
// size - 1).
int ui_input_box_run(ui_window *owner, const char *title, const char *prompt,
                     const char *initial, unsigned flags, char *buf, size_t size);

// ---- Font dialog (tasks 9.2.20, 18.5.2c) ----------------------------------
// A font dialog (a dialog) over owner (NULL: centered on the screen) working on font
// names (ui_font.h: "0".."4" or the path of an .fvf file): a list of ui_font_list's fonts
// shown by ui_font_display_name, a preview of sample text in the selected one (loaded
// with ui_font_load), Browse... (the Open file dialog filtered to *.fvf; the file joins the
// list and is selected), OK (default) and Cancel. initial is selected first; a name not
// in the folders is added as the first row. title NULL: "Font". Enter or a double-click
// on a row: OK; Esc and the close box: Cancel. cb (may be NULL) is the UI_DIALOG_DONE
// callback. NULL and errno on failure (EINVAL: initial NULL or neither 0-4 nor an
// absolute path).
ui_window *ui_font_dialog(ui_window *owner, const char *title, const char *initial,
                          ui_cb cb, void *user);
// The selected font name, valid until its UI_DIALOG_DONE callback returns; NULL and
// EINVAL for anything but a live font dialog.
const char *ui_font_dialog_font(ui_window *dlg);
// Blocking (ui_dialog_run): font is the initial pick; with UI_ID_OK the pick is written
// into it (size bytes), untouched otherwise. The result, or -1 and errno (EINVAL: font NULL,
// not NUL-ended in size, or a bad name; ENAMETOOLONG: the pick does not fit).
int ui_font_dialog_run(ui_window *owner, const char *title, char *font, size_t size);

// ---- Find dialog (task 9.4d2) ----------------------------------------------
#define UI_FIND_CASE 0x01   // match case (else ASCII letters fold)
#define UI_FIND_WORD 0x02   // whole words only
#define UI_FIND_UP   0x04   // search backward
#define UI_FIND_WRAP 0x08   // go on from the other end
#define UI_FIND_TEXT_MAX 128   // bytes, NUL included, of what and with
typedef enum { UI_FIND_NEXT, UI_FIND_REPLACE_ONE, UI_FIND_REPLACE_ALL } ui_find_action;
typedef struct {
    ui_find_action action;
    unsigned flags;
    char what[UI_FIND_TEXT_MAX];   // never "" in a UI_FIND event
    char with[UI_FIND_TEXT_MAX];   // "" in find mode
} ui_find_req;
// A Find (replace false) or Replace dialog over owner (a window; NULL:
// centered, owns nothing). It searches nothing: it hands the app requests.
// init (may be NULL) fills the fields and options. cb (may be NULL) gets
// UI_FIND (arg ui_find_req *, valid during the call) for each button press,
// and UI_DIALOG_DONE. Find: "Find Next" emits UI_FIND, then the dialog ends
// with UI_ID_OK. Replace: "Find Next", "Replace" and "Replace All" emit and
// the dialog stays; Cancel, Esc and the close box end it (UI_ID_CANCEL). The
// buttons are off while "Find what" is empty. Replace mode has no Direction
// (it searches down). The callback may open a message box over the dialog or
// change the owner's text. NULL and errno (EINVAL: owner not a window, text
// not NUL-ended or not UTF-8, unknown flags).
ui_window *ui_find_dialog(ui_window *owner, bool replace, const ui_find_req *init,
                          ui_cb cb, void *user);
// Blocking (ui_dialog_run): req in = the initial state (as init), out = the
// last request sent (action, flags, texts; untouched if none was), so F3 can
// repeat it. The result, or -1 and errno (EINVAL: req NULL, or as above).
int ui_find_dialog_run(ui_window *owner, bool replace, ui_find_req *req,
                       ui_cb cb, void *user);

// ---- File dialog (task 9.2.21) ---------------------------------------------
typedef enum { UI_FILE_OPEN, UI_FILE_SAVE, UI_FILE_FOLDER } ui_file_mode;
// A file dialog (a dialog) over owner (NULL: centered on the screen) to pick a
// file to open or save: the folder shown with an Up button, a list (folders
// first, as "name/"), a "File name:" field and, with a filter, a "Files of
// type:" drop-down; Open/Save (default) and Cancel. Enter or a double-click on
// a folder enters it, on a file picks it; Backspace in the list goes up; a
// path typed in the field (relative or absolute) enters a folder or picks a
// file, and a name with * or ? filters the list. `/` lists the volumes.
// Open: the file must exist. Save: no extension is added, an existing file asks
// "Replace it?", and `/` and `/sys` (and below) are refused as read-only.
// title NULL: "Open" or "Save As". path (may be NULL or ""): a folder to start
// in, or a file (its folder, its name in the field); else the folder the last
// file dialog of the process ended in, else the current folder. filter (may be
// NULL: all files): "label|pat;pat|label|pat", patterns matched on the name with
// fnmatch, e.g. "Markdown|*.md;*.markdown|All files|*"; the first pair is the
// initial type; folders are always listed. Paths are at most 255 bytes.
// UI_FILE_FOLDER picks a folder: the list shows folders only, the field is
// "Folder:", the button "Select", no types (filter must be NULL: EINVAL), title
// default "Select Folder". Select (or Enter in the field) returns the folder
// typed (relative or absolute; "Folder not found" if it isn't one), else the
// selected row's folder, else the folder shown; Enter or a double-click on a
// row only enters it. `/` may be returned; read-only folders are not refused.
// cb (may be NULL) is the UI_DIALOG_DONE callback. NULL and errno on failure
// (EINVAL: bad mode, malformed filter, a filter in folder mode).
ui_window *ui_file_dialog(ui_window *owner, ui_file_mode mode, const char *title,
                          const char *path, const char *filter, ui_cb cb, void *user);
// The picked absolute path, valid until its UI_DIALOG_DONE callback returns
// (with UI_ID_OK; NULL before); NULL and EINVAL for anything but a live file
// dialog.
const char *ui_file_dialog_path(ui_window *dlg);
// Blocking (ui_dialog_run): path in = the start (as above), out on UI_ID_OK =
// the absolute path picked, untouched otherwise. The result, or -1 and errno
// (EINVAL: path NULL, size 0, path not NUL-ended in size, bad mode or filter;
// ENAMETOOLONG: the picked path doesn't fit in size - 1, path untouched).
int ui_file_dialog_run(ui_window *owner, ui_file_mode mode, const char *title,
                       const char *filter, char *path, size_t size);
