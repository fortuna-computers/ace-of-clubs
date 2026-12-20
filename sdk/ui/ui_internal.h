// The widget library's shared internals (ui.h is the interface). Each
// ui_*.c file has one job:
// - ui_widget.c: the tree, create and (deferred) destroy, move, enable,
//   show, flags, user data, callbacks; argument checks and error lines.
// - ui_text.c, ui_utf8.c: the generic text (set/get, auto size, lines) and
//   UTF-8 helpers.
// - ui_label.c, ui_button.c, ui_check.c, ui_radio.c (with ui_toggle.c, their
//   shared look and input), ui_field.c (with ui_edit.c, its pure buffer): the
//   widgets.
// - ui_window.c: windows on the WM, the window proc (face, Tab, Enter,
//   Esc), the WM's events (close, resize, menu, focus, lost, theme).
// - ui_popup.c: popups, floating windows owned by a widget (the drop-down's list).
// - ui_scroll.c: the scrollbar.
// - ui_area.c (with ui_rows.c, its layout, and ui_edit.c): the text area.
// - ui_hex.c: the hex view.
// - ui_group.c, ui_image.c, ui_progress.c: group box, image, progress bar.
// - ui_slider.c: the slider.
// - ui_items.c, ui_list.c, ui_dropdown.c: the rows store, the list box and the drop-down.
// - ui_tabs.c: the tab strip.
// - ui_split.c: the split.
// - ui_color.c: the color drop-down and the swatch.
// - ui_tree_store.c: the tree view's nodes and visible rows (pure).
// - ui_drag.c: drag and drop (the gesture and the target; the list box arms it).
// - ui_input.c: mouse and keyboard routing, focus and Tab order.
// - ui_context.c: context menus (UI_MSG_CONTEXT's bubbling, ui_popup_menu and
//   the WM's answers).
// - ui_clip.c: the clipboard (ui_clip_*), ui_widget_edit, and what the text
//   field and area share for it (keys, paste filtering, the built-in menu).
// - ui_paint.c: dirty areas, the flush (one draw batch per window), the
//   ui_draw_* helpers.
// - ui_dialog.c: dialogs (modal windows): end, the nested run, aborts.
// - ui_loop.c: ui_init/ui_exit, ui_run, ui_dispatch, fd watches, timers.
// - ui_theme.c: the color table.
// Only ui_backend.h talks to the WM.
#pragma once

#include <stdalign.h>
#include <stddef.h>

#include "ui.h"
#include "ui_backend.h"
#include "art.h"

#define UI_MAGIC 0x55495747u   // "UIWG": a live widget

// Private messages (ui.h's are the public ones).
#define UI_MSG_POPUP_CLOSED 1000   // arg NULL: the widget's popup closed by itself
#define UI_MSG_DRAG_BEGUN 1002     // arg bool *: UI_DRAG_BEGIN was accepted (a drag started) or not
#define UI_MSG_DRAG_SCROLL 1003    // arg ui_drag_scroll *: see below
#define UI_MSG_DRAG_HOVER 1004     // arg ui_drag_hover *: see below
#define UI_MSG_MENU_CLOSED 1001    // arg NULL: a popup menu the widget opened closed (after UI_MSG_MENU)
#define UI_MSG_LOST 1005           // arg NULL: the card forgot images and fonts (WM_EV_LOST): upload again

typedef struct {
    int x, y, w, h;
} ui_rect;

typedef struct {
    int event;
    ui_cb cb;
    void *user;
} ui_handler;

// What only a window (a root widget) has.
typedef struct {
    int id;                    // the WM's window id
    ui_widget *focus;          // the focused widget (NULL: none yet)
    ui_widget *def, *cancel;   // DEFAULT_KEY on Enter / Esc
    ui_widget *capture;        // gets the mouse until every button is up
    unsigned buttons;          // buttons held (bit n = button n)
    bool keyboard;             // the WM gave this window the keyboard
    ui_widget *next;           // the next window
    int gx, gy;                // the client part's position on screen (last GEOMETRY)
    ui_widget *popup;          // this window's open popup (a root), NULL: none
    ui_widget *owner;          // for a popup: the widget that opened it
    bool dialog;               // made by ui_dialog_new
    bool ended;                // a dialog: ended (ui_dialog_end, or aborted)
    ui_widget *dlg_owner;      // a dialog: the window it blocks; NULL: none
    struct {                   // a scroll the card does at the next flush (ui__scroll_area)
        bool pending;
        ui_rect r;             // window coordinates
        int dx, dy, fill;
    } scroll;
} ui_win;

struct ui_widget {
    uint32_t magic;            // UI_MAGIC while allocated
    ui_widget *parent;         // NULL for a window
    ui_widget *first, *last;   // children, in creation order (later on top)
    ui_widget *prev, *next;    // siblings
    ui_proc proc;
    int x, y, w, h;            // in the parent's coordinates
    unsigned flags;            // UI_FOCUSABLE...
    bool disabled, hidden;     // itself (ui_widget_enabled/visible add the parents)
    bool dying;                // destroyed, freed after the dispatch
    bool see_through;          // the mouse passes to what lies under it where no child is hit (ui_view's field panes)
    int tab_index;
    const ui_widget *tab_as;   // NULL, or the widget whose place in the Tab order this one takes (ui_view's form fields)
    unsigned serial;           // creation order
    int font;
    char *text;                // NULL: ""
    bool auto_w, auto_h;       // size follows the text (UI_MSG_FIT)
    void *user;
    ui_handler *handlers;
    int nhandlers;
    ui_rect dirty;             // to repaint, window coordinates (w 0: nothing)
    ui_win *win;               // a window's part; NULL for other widgets
    alignas(max_align_t) unsigned char data[];   // the proc's block
};

// The library's state.
typedef struct {
    bool connected;
    ui_widget *windows;        // roots, linked by win->next
    int depth;                 // > 0: inside a dispatch or a proc/callback
    bool reap;                 // widgets are dying
    bool quit;
    unsigned serial;
    ui_widget *hover;          // under the pointer (ENTER sent)
    ui_widget *painting;       // in UI_MSG_PAINT: the only one that may draw
    int paint_x, paint_y;      // its origin in the window
} ui_state;

extern ui_state ui_g;

// ---- ui_widget.c ----
// Log "ui: fn: what" on stderr and set errno to err; returns -1.
int ui__fail(const char *fn, int err, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
// w is allocated (dying allowed): false after logging.
bool ui__valid(ui_widget *w, const char *fn);
// w is allocated and not dying: false after logging.
bool ui__alive(ui_widget *w, const char *fn);
// Send msg to w's proc (counts as a callback: destroys are deferred).
int ui__send(ui_widget *w, int msg, void *arg);
ui_widget *ui__root(ui_widget *w);
// w's rectangle in window coordinates, and cut by its parents'.
ui_rect ui__abs_rect(ui_widget *w);
ui_rect ui__clip_rect(ui_widget *w);
bool ui__in_subtree(ui_widget *w, ui_widget *top);
// Free dying widgets (DESTROY first, children first); close dying windows.
void ui__reap(void);
// A dying window off the screen now, not at the reap (tell_wm false: the
// WM is gone, just forget its id).
void ui__window_close_now(ui_widget *root, bool tell_wm);
// Mark root (a window) and its tree dying.
void ui__destroy_tree(ui_widget *root);
// Every widget of a window, in painter's order (parents before children).
typedef void (*ui__visit_fn)(ui_widget *w, void *ctx);
void ui__visit(ui_widget *w, ui__visit_fn fn, void *ctx);

ui_rect ui__intersect(ui_rect a, ui_rect b);
ui_rect ui__bounds(ui_rect a, ui_rect b);   // bounding rectangle (empty ones ignored)
bool ui__empty(ui_rect r);

// Resize and move without making the size explicit (ui_widget_move does).
void ui__place(ui_widget *w, int x, int y, int width, int height);

// ---- ui_text.c ----
// Constructor of a widget with a text: copies the text (invalid UTF-8:
// EINVAL, NULL), a w or h of 0 means auto, then fits and sets flags.
ui_widget *ui__text_widget_new(const char *fn, ui_widget *parent, ui_proc proc, int x, int y,
                               int w, int h, const char *text, size_t data_size,
                               unsigned flags);
// Ask w's proc for its fitted size and apply it to the auto dimensions.
void ui__refit(ui_widget *w);
// The text's lines (split on \n; "" has none): their count and the widest
// one in pixels, in w's font.
int ui__text_extent(ui_widget *w, const char *text, int *width);
// Draw the lines of text at y, each aligned (UI_ALIGN_*) inside the x range
// [x, x + width).
void ui__draw_lines(ui_widget *w, const char *text, int x, int y, int width, int align, int fg);
// Word wrap (task 9.2.12b): a malloc'd copy of text with \n where lines break
// (at spaces, which are dropped; the text's own \n kept; a word wider than
// width cut between code points; at least one code point per line). measure
// gives the pixel width of the first n bytes of s. NULL: out of memory.
char *ui__wrap(const char *text, int width,
               int (*measure)(void *ctx, const char *s, size_t n), void *ctx);
// UTF-8 (ui_utf8.c). next/prev: byte index of the following / preceding
// code point (an invalid byte counts as one); count: code points.
// (ui_utf8.h has ui__utf8_step and ui__utf8_count_n, for text that is not NUL-ended.)
bool ui__utf8_valid(const char *s);
size_t ui__utf8_count(const char *s);
size_t ui__utf8_next(const char *s, size_t i);
size_t ui__utf8_prev(const char *s, size_t i);

// ---- ui_window.c ----
// ui_window_new's work, for a dialog too (owner: a WM window id, 0 none).
ui_window *ui__window_new(const char *fn, const char *title, int w, int h, unsigned flags,
                          int owner, bool modal);
ui_widget *ui__window_by_id(int id);
void ui__window_event(const wm_event *ev);
int ui__live_windows(void);

// A window made of an existing WM window id: linked, painted, CREATE sent.
ui_widget *ui__window_make(int id, int w, int h);

// Send k as UI_MSG_DEFAULT_KEY to the window's default widget (what Enter
// does): 1 when there was one to send it to, 0 when not.
int ui__window_default_key(ui_widget *w, ui_key *k);

// ---- ui_dialog.c (task 9.2.12a) ----
// root (a window) is being destroyed: a dialog that hasn't ended ends with
// UI_ID_CANCEL, and is destroyed by that (true: nothing more to do); any
// other window's chain of dialogs ends with -1/ECANCELED, newest first.
bool ui__dialog_destroying(ui_widget *root);
// Every dialog that hasn't ended ends with -1 and err, newest first
// (ui_exit: ECANCELED; the WM gone: ECONNRESET).
void ui__dialogs_abort_all(int err);

// ---- ui_loop.c ----
// Wait until the WM's fd or a watched fd is ready or the next timer is due
// (ui_run's and ui_dialog_run's wait). 0, or -1 and errno (logged as fn).
int ui__loop_wait(const char *fn);

// ---- ui_popup.c (floating windows owned by a widget; one per window) ----
// Open a popup of w x h whose corner is at x, y from owner's corner. NULL
// and errno on failure. The popup's root paints FACE; the caller adds
// widgets. While it is open the owner window's keys go to the popup's
// focused widget, then to owner alone (ui__popup_key).
ui_widget *ui__popup_open(ui_widget *owner, int x, int y, int w, int h);
// Close it without telling the owner.
void ui__popup_close(ui_widget *popup);
// Closed by someone else (the WM, the owner's window): UI_MSG_POPUP_CLOSED
// to the owner. No-ops when there is no popup.
void ui__popup_dismiss(ui_widget *owner_root);
void ui__popup_outside(ui_widget *popup);
// w is hidden, disabled or dying: a popup it owns goes with it.
void ui__popup_forget(ui_widget *w);
// The widget's rectangle on screen, and the screen's size (false: unknown).
ui_rect ui__screen_rect(ui_widget *w);
bool ui__screen_size(int *w, int *h);
// A key for a window with a popup: 1 when it is spent, 0 when the popup
// closed meanwhile and the key goes on its normal way.
int ui__popup_key(ui_widget *owner_root, ui_key *k);

// ---- ui_context.c (task 9.2.9) ----
// UI_MSG_CONTEXT to w at (x, y) in w's coordinates, bubbling up to the
// first enabled widget that handles it.
void ui__context(ui_widget *w, int x, int y, bool keyboard);
// The WM's answer to a popup menu: MENU_POPUP_DONE, or an ERROR for
// MENU_POPUP (the asking widget's entry is dropped).
void ui__menu_done(const wm_event *ev);
void ui__menu_refused(int window);
// The library disconnects: nothing waits for an answer any more.
void ui__menu_reset(void);

// ---- ui_drag.c ----
// During a drag the widget under the pointer gets UI_MSG_DRAG_SCROLL: query
// (step false: y is in, dir the answer: -1 up, 1 down, 0 none), then every
// 100 ms with step true, scroll one row in dir.
typedef struct {
    int y;
    int dir;
    bool step;
} ui_drag_scroll;
// The widget a drag is over gets UI_MSG_DRAG_HOVER after each UI_DRAG_OVER
// (leave false, x/y in its coordinates), and once with leave true when the
// pointer goes to another widget or the drag ends (the tree's auto-expand).
typedef struct {
    int x, y;
    bool leave;
} ui_drag_hover;
// A press on a selected row of w (widget coordinates): true when a drag may
// start (w has a UI_DRAG_BEGIN callback). Release or the 4 px move decides.
bool ui__drag_arm(ui_widget *w, int x, int y);
// The pointer moved in window root (window coordinates, buttons held): true
// when the drag took the move (the capturing widget must not see it).
bool ui__drag_motion(ui_widget *root, int x, int y, unsigned mods, unsigned buttons);
// The left button went up in root.
void ui__drag_release(ui_widget *root, int x, int y, unsigned mods);
// Esc in root: true when it cancelled a drag.
bool ui__drag_key(ui_widget *root, int hid);
// w is going away.
void ui__drag_forget(ui_widget *w);
void ui__drag_reset(void);
// The topmost visible widget of root at x, y (window coordinates), NULL outside.
ui_widget *ui__hit(ui_widget *root, int x, int y);

// ---- ui_input.c ----
void ui__card_event(ui_widget *root, const FcEvent *ev);
// The focus is on a widget that can't have it (hidden, disabled, dying):
// move it to the next one in Tab order; give a window without focus its
// first focusable widget.
void ui__focus_fix(ui_widget *root);
// w is going away (hidden, disabled, dying): pointers to it are dropped.
void ui__forget(ui_widget *w);
bool ui__focus_next(ui_widget *root, int dir);
void ui__set_focus(ui_widget *root, ui_widget *w);
// a before b in Tab order.
bool ui__tab_before(const ui_widget *a, const ui_widget *b);

// ---- ui_paint.c ----
void ui__dirty_add(ui_widget *w, ui_rect r);
// Repaint whatever lies in r (window coordinates) in root's window.
void ui__invalidate_area(ui_widget *root, ui_rect r);
// Scroll the contents of r (w's coordinates) by dx, dy pixels (positive: the contents move
// left / up) with the card's scroll command at the next flush, and repaint only the strip
// scrolled in: the pixels already shown are not drawn again (16.28d). fill is the strip's color
// until it is painted. Falls back to repainting r when the scroll is a whole view or more,
// when r is not fully visible, or when another rectangle of the window has one pending.
// w's own dirty area inside r moves with the contents.
void ui__scroll_area(ui_widget *w, ui_rect r, int dx, int dy, int fill);
void ui__invalidate_all(ui_widget *root);
// Repaint w's area, parents included: for a change in a transparent widget,
// whose old pixels sit on its parent's paint. Nothing when w is hidden.
void ui__invalidate_behind(ui_widget *w);
// Paint what is dirty in every window: one draw batch each.
void ui__flush(void);
void ui__paint_free(void);

// ---- ui_theme.c ----
int ui__theme_fetch(void);
void ui__theme_defaults(void);
void ui__theme_changed(void);

// ---- ui_press.c (the press state of the button, check box and radio button) ----
typedef struct {
    bool mouse;      // pressed with the mouse, pointer still over the widget
    bool captured;   // the left button is held, from this widget's press
    bool space;      // Space is down
} ui__press;

bool ui__press_looks_pressed(const ui__press *p);

// Handles the messages that press a widget: left mouse down, move, up, Space down and up,
// focus out (cancels a Space press) and disabling. activate runs on release over the
// widget or on Space up. Returns what the widget proc returns for a message it handled
// (1, or 0 for what is not a press: another button or key, Space up with no Space down), or -1
// when the message is none of those (the proc goes on).
int ui__press_msg(ui_widget *w, ui__press *p, int msg, void *arg, void (*activate)(ui_widget *));

// ---- ui_toggle.c (check box and radio button) ----
// The state both keep first in their data block.
typedef struct {
    ui__press press;
    bool on;         // checked / selected
} ui_toggle;

typedef struct {
    // Draw the 13x13 box at y; inner: FIELD, or FACE while pressed; mark:
    // the color of the mark (FIELD_TEXT, or TEXT_DISABLED).
    void (*box)(ui_widget *w, int y, int inner, int mark, bool on);
    // The user released the mouse or Space over the widget.
    void (*activate)(ui_widget *w);
} ui_toggle_ops;

// The messages both share (fit, paint, mouse, Space, focus, enable);
// anything else goes to ui_default_proc.
int ui__toggle_proc(ui_widget *w, int msg, void *arg, const ui_toggle_ops *ops);

// ---- ui_undo.c (the undo history of a text field or area, task 9.4d1; pure) ----
// A list of steps, each a replacement of `rlen` bytes at `pos` (text `removed`)
// by `ilen` bytes (`inserted`), and the cursor and anchor from before it.
// `done` steps are applied; the ones after them can be redone.
#define UI_UNDO_MAX 32768   // bytes of stored text (removed + inserted) per widget

enum { UI_UNDO_OTHER, UI_UNDO_TYPE, UI_UNDO_DELETE,
       UI_UNDO_BYTES };   // what made a step (BYTES: typing in the hex view)

typedef struct {
    size_t pos, rlen, ilen;
    char *removed, *inserted;   // malloc'd, not NUL-ended; NULL when empty
    size_t cur, anchor;         // the selection before the step
    int kind;
} ui_undo_step;

typedef struct {
    ui_undo_step *steps;
    int n, done, cap;
    size_t bytes;               // stored text
    bool open;                  // the last applied step may take more (a run)
} ui_undo;

// Add a step (a run of typing or deleting joins the last one; see the plan
// rules in ui_undo.c). Steps that were undone are dropped. 0 or ENOMEM (the
// history is then cleared).
int ui__undo_record(ui_undo *u, int kind, size_t pos, const char *removed, size_t rlen,
                    const char *inserted, size_t ilen, size_t cur, size_t anchor);
void ui__undo_seal(ui_undo *u);                // the next edit starts a new step
bool ui__undo_can_undo(const ui_undo *u);
bool ui__undo_can_redo(const ui_undo *u);
// The step to take back (NULL when none); `taken` then moves it to the redo side.
const ui_undo_step *ui__undo_back(const ui_undo *u);
void ui__undo_taken(ui_undo *u);
// The step to apply again (NULL when none); `applied` moves it back.
const ui_undo_step *ui__undo_forward(const ui_undo *u);
void ui__undo_applied(ui_undo *u);
void ui__undo_clear(ui_undo *u);               // drops every step (keeps the memory of the list)
void ui__undo_free(ui_undo *u);

// ---- ui_edit.c (the text field's buffer; offsets are bytes on code point starts) ----
typedef struct {
    char *text;        // malloc'd, NUL-ended; NULL: ""
    size_t max;        // bytes; 0: no limit
    size_t cur, anchor;   // the selection lies between them
    bool one_word;     // password: word moves jump to the ends (and no undo history)
    ui_undo undo;
} ui_edit;

const char *ui__edit_str(const ui_edit *e);
size_t ui__edit_len(const ui_edit *e);
bool ui__edit_has_selection(const ui_edit *e);
void ui__edit_range(const ui_edit *e, size_t *start, size_t *end);   // ordered
size_t ui__edit_snap(const ui_edit *e, size_t i);   // clamped, moved back to a code point start
// The next four return 0, ENOSPC (over max: nothing changed), EINVAL (set:
// text over max), or ENOMEM. The cursor ends after what was written.
int ui__edit_set(ui_edit *e, const char *s);        // clears the history
int ui__edit_insert(ui_edit *e, const char *s);   // replaces the selection; its own undo step
int ui__edit_type(ui_edit *e, const char *s);     // the same, as typing: a run joins one step
// Replace bytes [from, to) (snapped, clamped; from > to swapped by the caller:
// EINVAL) with s, one undo step, the cursor after it. As insert's errors.
int ui__edit_replace(ui_edit *e, size_t from, size_t to, const char *s);
// Undo or redo one step: *changed tells whether there was one. 0, ENOSPC (it
// would pass max: nothing changes) or ENOMEM. The cursor and the selection go
// back as they were before the step (redo: the cursor after the text).
int ui__edit_undo(ui_edit *e, bool *changed);
int ui__edit_redo(ui_edit *e, bool *changed);
bool ui__edit_can_undo(const ui_edit *e);          // false for a password edit
bool ui__edit_can_redo(const ui_edit *e);
void ui__edit_free(ui_edit *e);                    // the history (the text is the widget's)
int ui__edit_set_max(ui_edit *e, size_t max);      // cuts at a whole code point
// Delete the selection, or one code point (or word) before (dir < 0) or
// after (dir > 0) the cursor; *changed tells whether anything went.
int ui__edit_delete(ui_edit *e, int dir, bool word, bool *changed);
void ui__edit_move(ui_edit *e, size_t to, bool extend);
void ui__edit_select(ui_edit *e, size_t start, size_t end);
size_t ui__edit_word_prev(const ui_edit *e, size_t i);
size_t ui__edit_word_next(const ui_edit *e, size_t i);
// The run of one class (word, blank, other) around the character at byte i,
// for a double-click; never a line break. i at the end or on a '\n': the
// character before it, else the empty range at i. one_word: all the text.
void ui__edit_word_at(const ui_edit *e, size_t i, size_t *from, size_t *to);
// Add s at the end without touching the cursor or the selection. Past max,
// whole lines go from the start (the text area's log: ui_area_append); cur
// and anchor move back by what went (0 when theirs went). 0, or ENOMEM.
int ui__edit_append(ui_edit *e, const char *s);

// ---- ui_clip.c: the clipboard for the text field and area (task 9.2.13) ----
// The editing command of a key (Ctrl+X/C/V, Shift+Del, Ctrl+Ins,
// Shift+Ins); -1 for other keys.
int ui__clip_key(const ui_key *k);
// Ctrl+Z, Alt+Backspace: UI_EDIT_UNDO; Ctrl+Y: UI_EDIT_REDO; else -1. Only the
// text field and area use it (the code editor keeps its own).
int ui__undo_key(const ui_key *k);
// The clipboard's text made fit for a paste: for a field (multiline false)
// line breaks become spaces, for an area "\r\n" and "\r" become "\n" and
// tabs stay; other controls (< 0x20, 0x7F) go. Cut to room bytes at a
// whole code point. malloc'd; NULL on error (logged, errno set).
char *ui__clip_paste_text(bool multiline, size_t room);
// The built-in Cut / Copy / Paste / Select All menu at c's point on w
// (the items' ids: the command + 1). 0, or -1 (logged).
int ui__clip_menu(ui_widget *w, const ui_context *c, bool can_cut, bool can_copy,
                  bool can_paste);
// The same with an Undo item and a separator first (text field and area).
int ui__clip_menu_undo(ui_widget *w, const ui_context *c, bool can_undo, bool can_cut,
                       bool can_copy, bool can_paste);
// The command of a built-in menu item id; -1 for another id.
int ui__clip_menu_cmd(int id);

// ---- ui_textedit.c: what the text field and the text area share (16.26d) ----
// The blinking caret: keep one in the widget's data; call ui__caret_sync on focus, enable and
// each change (restart shows the caret and starts a new period) and ui__caret_stop on destroy.
typedef struct {
    ui_widget *w;    // set by ui__caret_sync
    bool on;         // the caret is in its visible half
    int timer;       // the blink timer's id; 0: none
    ui_rect r;       // where the caret was last drawn (w 0: unknown): a blink repaints only it
} ui__caret;
void ui__caret_sync(ui_widget *w, ui__caret *c, bool restart);
void ui__caret_stop(ui__caret *c);
int ui__cell_w(ui_widget *w);                    // the width of one cell ("0"), at least 1
bool ui__is_printable(uint32_t ch);               // a character a key may type
void ui__out_of_memory(const char *fn);           // logs it, for the widget fn
// The clipboard text a paste into e would take (multiline: keeps line ends), cut to the room
// left under e's maximum; NULL on an error or nothing (as ui__clip_paste_text).
char *ui__edit_paste_text(const ui_edit *e, bool multiline);

// ---- ui_rows.c: the text area's layout (task 9.2.11) ----
// A string cut into rows, with no widgets and no drawing. A '\n' ends a
// row; the text after the last one is a row even when empty. Wrap (cells >=
// 1): break after the last space or tab of the row (the space stays at its
// end, and may stick out past the edge), else cut the word at the edge; a
// row takes at least one code point. A '\t' goes to the next multiple of 8
// cells from the row's start. One code point is one cell.
typedef struct {
    size_t *start;   // byte offset of each row's first code point (malloc'd)
    int n, cap;      // rows (at least 1: "" is one empty row)
    int widest;      // cells of the widest row (for NOWRAP's horizontal bar)
} ui_rows;
int ui__rows_layout(ui_rows *r, const char *s, int cells, bool wrap);   // 0 or ENOMEM
void ui__rows_free(ui_rows *r);
// The row of a byte. At a wrap break the byte ends row k and starts row k+1:
// row_end picks k (the cursor drawn after the last cell of row k).
int ui__rows_find(const ui_rows *r, const char *s, size_t byte, bool row_end);
// Cells from the row's start to byte, tabs expanded.
int ui__rows_col(const ui_rows *r, const char *s, int row, size_t byte);
// The boundary nearest to column col (a column inside a tab goes to its
// nearer side), clamped to the row's end.
size_t ui__rows_byte(const ui_rows *r, const char *s, int row, int col);
// Where the row ends: before its '\n', or the next row's start at a wrap break.
size_t ui__rows_end(const ui_rows *r, const char *s, int row);

// ---- ui_hex.c (task 9.16a1): pure helpers, for the host test ----
// One row's text (78 characters, NUL-ended in out): the offset, n (<= 16)
// bytes of b in hex and ASCII, a short row padded.
void ui__hex_row_text(char out[80], const uint8_t *b, size_t n, size_t off);
// A cell column of the row's text -> the byte in the row (0-15; 16 past the
// ASCII column's end) and the pane (0 hex, 1 ASCII, -1 the offset).
int ui__hex_hit(int cell_x, int *pane);

// ---- ui_scroll.c ----
// An arrow button (FACE, bevel, a triangle: dir 0 up, 1 down, 2 left, 3 right);
// pressed: sunken and shifted; active: TEXT instead of TEXT_DISABLED. Used
// by the drop-down too.
void ui__draw_arrow(ui_widget *w, int x, int y, int bw, int bh, int dir, bool pressed,
                    bool active);
#define UI_REPEAT_DELAY_MS 400   // a held scrollbar button repeats after this
#define UI_REPEAT_MS 50          // and then at this interval
#define UI_THUMB_MIN 8           // the thumb's shortest length
// Row scrolling shared by the list box and the tree view (top: the first visible row).
// Where the top should be so that row i shows: top itself when it does, else the nearest.
int ui__vscroll_reveal(int top, int vis, int i);
// Scroll to row t clamped to 0..max, and the bar (may be NULL) with it: true when it moved
// (the caller repaints).
bool ui__vscroll_set_top(int *top, ui_widget *bar, int t, int max);
// Show or hide the scrollbar (n rows, vis visible, border pixels around the rows) and set its
// range and value; clamps *top first. true when *top was clamped (the caller repaints).
// head: pixels between the border and the rows that the bar leaves free (a list's header).
bool ui__vscroll_layout(ui_widget *w, ui_widget *bar, bool *bar_shown, int border, int head, int n,
                        int vis, int *top);

// ---- ui_items.c (the rows of a list box; the drop-down uses it too) ----
typedef struct {
    char *text;        // malloc'd UTF-8
    intptr_t data;
    bool selected;
    int icon;          // a list box's image slot for the row, -1: none (ui_list_set_icon)
} ui_item;

typedef struct {
    ui_item *v;
    int n, cap;
} ui_items;

// 0, or an errno value: EINVAL (index out of range, NULL or invalid UTF-8
// text), ENOMEM. Nothing changes on an error. insert: index n appends.
int ui__items_insert(ui_items *it, int index, const char *text, intptr_t data);
int ui__items_remove(ui_items *it, int index);
int ui__items_set_text(ui_items *it, int index, const char *text);
void ui__items_clear(ui_items *it);

// ---- ui_list.c: the list box (task 9.2.7) ----
// Rows come from ui_items; see ui.h.
// The list a drop-down shows in its popup: it draws the rows of `shared`
// (the drop-down's store, not copied), highlights the current row instead
// of the selection and never changes the store; the row it picked (Enter,
// a click, a release over it) is announced as UI_ACTIVATE, to be read with
// ui_list_current.
ui_widget *ui__list_new_popup(ui_widget *parent, int x, int y, int w, int h, ui_items *shared);
// The store changed under it (rows gone or added): clamp, relayout, repaint.
void ui__list_refresh(ui_widget *w);
void ui__list_set_current(ui_widget *w, int index);   // and show it
// Draw text cut to what fits in room pixels.
void ui__draw_cut(ui_widget *w, const char *text, int x, int y, int room, int color);
// A dotted horizontal or vertical line (dots on even widget coordinates); EINVAL when slanted.
int ui__draw_dots(ui_widget *w, int x1, int y1, int x2, int y2, int color);

// ---- ui_tabs.c (task 9.5a) ----
// A tab's width for a cell width, its text length in characters and its marks (pure).
int ui__tabs_width(int cell_w, int text_cells, bool modified, bool closable);

// ---- ui_split.c (task 9.5b) ----
#define UI_SPLIT_BAR 4
// Where the panes and the bar go along a split of `total` pixels (pure). fixed: the pane
// that keeps `size`, clamped to its minimum and to what the other's minimum leaves; a
// split too small for both minimums gives the other pane its minimum and the fixed pane
// the rest, not below 0. A hidden pane has length 0 and the other fills the split.
typedef struct {
    int pos[2], len[2];   // each pane along the split
    int bar;              // the bar's start, -1: none
    int size;             // the fixed pane's clamped size
} ui_split_geom;
ui_split_geom ui__split_layout(int total, int fixed, int size, const int min[2],
                               const bool shown[2]);

// ---- ui_dropdown.c (task 9.2.8) ----
// ui_list_* on a drop-down: its rows, NULL when w is something else.
ui_items *ui__dropdown_items(ui_widget *w);
// Its rows changed: refit, repaint, refresh an open list.
void ui__dropdown_changed(ui_widget *w);
// ui_color.c marks its drop-downs, and asks whether one is its own.
void ui__dropdown_set_color(ui_widget *w);
bool ui__dropdown_is_color(ui_widget *w);

// ---- ui_tree_store.c: the tree view's nodes (task 9.2.17a) ----
// A node is named by its pointer, stable for its life; removing a node frees
// it and its subtree, so a pointer kept after that dangles (the program's
// bug, as with free). Top-level nodes are the kids of a hidden root, which
// is their parent here (the widget shows it as NULL).
typedef struct ui_tree_node ui_tree_node;
struct ui_tree_node {
    ui_tree_node *parent;      // the hidden root for top-level nodes; NULL: the root itself
    ui_tree_node **kids;       // growable, owned
    int nkids, cap;
    char *text;                // owned copy, valid UTF-8
    intptr_t data;
    int icon;                  // card slot, -1: none
    bool expanded, expandable; // expandable: shows [+] before it has kids (UI_EXPAND fills it)
    void *owner;               // the store it belongs to (the boundary check)
};

typedef struct {
    ui_tree_node root;         // hidden: its kids are the top level
    ui_tree_node **rows;       // the visible rows, depth first, rebuilt when stale
    int *depth;                // each row's level (0: top)
    int nrows, rows_cap;
    bool stale;
    unsigned removals;         // counts removals (the widget's callback guard)
} ui_tree_store;

// Errors as ui_items: 0 or an errno value, nothing changed on an error,
// no logging (the widget logs at the API boundary).
void ui__tree_init(ui_tree_store *s);
void ui__tree_free(ui_tree_store *s);   // every node
// n != NULL and a live node of s.
bool ui__tree_owned(const ui_tree_store *s, const ui_tree_node *n);
// parent NULL: the top level; index == its child count appends. EINVAL: a
// parent not in s, index out of range, NULL or invalid UTF-8 text; ENOMEM.
int ui__tree_insert(ui_tree_store *s, ui_tree_node *parent, int index, const char *text,
                    intptr_t data, ui_tree_node **out);
int ui__tree_remove(ui_tree_store *s, ui_tree_node *n);             // and its subtree
int ui__tree_remove_children(ui_tree_store *s, ui_tree_node *n);    // n NULL: all (clear)
int ui__tree_set_text(ui_tree_store *s, ui_tree_node *n, const char *text);
int ui__tree_index(const ui_tree_node *n);   // its place among its siblings
void ui__tree_set_expanded(ui_tree_store *s, ui_tree_node *n, bool on);
bool ui__tree_visible(const ui_tree_store *s, const ui_tree_node *n);   // every ancestor expanded
// Rebuild rows/depth if stale; the row count, or -1 when out of memory.
int ui__tree_rows(ui_tree_store *s);
int ui__tree_row_of(ui_tree_store *s, const ui_tree_node *n);   // -1: hidden
// Who takes the selection if n goes: the next sibling, else the previous,
// else the parent, else NULL.
ui_tree_node *ui__tree_after_remove(const ui_tree_node *n);
bool ui__tree_has_box(const ui_tree_node *n);   // kids or expandable: the [+]/[-] box
bool ui__tree_contains(const ui_tree_node *a, const ui_tree_node *n);   // n is a or below a

// ---- ui_field.c ----
#define UI_CURSOR_BLINK_MS 500

// ---- ui_paint.c, for ui_msgbox.c ----
// Cell size of a built-in (0-4) or loaded (ui_font.c) font slot; false for another slot.
bool ui__font_cell(int slot, int *cell_w, int *cell_h);
// Sets w's font to the slot of font name (ui_font.h), or 0 when it cannot be loaded (task 18.7.1b).
void ui__theme_font(ui_widget *w, const char *name);
// A polygon (at most 256 points) filled or as a closed outline; PAINT only.
// pts: n x, y pairs, in widget coordinates.
int ui__draw_polygon(ui_widget *w, const int (*pts)[2], int n, int color, bool fill);

// Art sheet images (ui_art.c; <art.h>): the card slot of img with its ink pixels in color ink
// (uploaded on first use, again after UI_MSG_LOST), -1 and errno on failure; and ui_draw_image of it.
int ui__art_slot(const art_image *img, int ink);
void ui__art_lost(void);
void ui__art_reset(void);
// Loaded font files (ui_font.c): upload again after UI_MSG_LOST; free at ui_shutdown.
void ui__font_lost(void);
void ui__font_reset(void);
// ui_texttheme.c: tests point the text theme folders (built-in, yours) at scratch ones; NULL: the real ones.
void ui__theme_set_dirs(const char *sys, const char *sd);
int ui__draw_art(ui_widget *w, int x, int y, const art_image *img, int ink);

// ---- ui_msgbox.c / ui_inputbox.c (task 9.2.12b) ----
// text wrapped to at most max_px (font cell cw x ch): the malloc'd copy, its
// line count and widest line in pixels. NULL (ENOMEM): out of memory.
char *ui__box_wrap(const char *text, int cw, int max_px, int *lines, int *widest);
// The widest content of a box: 2/3 of the screen's width less the margins.
int ui__box_max_width(void);
// The box's private first child, holding the box's field (NULL for a
// message box): its way to know what kind of dialog it is.
ui_widget *ui__box_tag_new(ui_window *dlg, ui_widget *field);
ui_widget *ui__box_tag_field(ui_window *dlg);   // NULL: not an input box
#define UI_BOX_MARGIN 12
#define UI_BOX_GAP 8
// The common width of buttons with these labels (at least 64).
int ui__box_button_w(const char *const *labels, int n, int cw);
// A button of dlg whose click ends the dialog with result id.
ui_widget *ui__box_button(ui_window *dlg, const char *label, int id, int x, int y, int w, int h);

// ---- ui_filedir.c (task 9.2.21): the file dialog's folder and path rules ----
#define UI_FD_MAX_TYPES 16
#define UI_FD_PATH_MAX 255          // the longest path the dialog handles
typedef struct {
    char *buf;                      // owned: the filter string with '|' turned into NUL
    int n;
    const char *label[UI_FD_MAX_TYPES];
    const char *pats[UI_FD_MAX_TYPES];   // "pat;pat"
} ui_fd_filter;
typedef struct {
    char *name;
    bool dir;
} ui_fd_entry;
// Parse "label|pat;pat|label|pat" (NULL: no types, n = 0). -1 and EINVAL when
// malformed (an empty label or pattern list, an odd number of fields).
int ui__fd_filter_parse(const char *filter, ui_fd_filter *f);
void ui__fd_filter_free(ui_fd_filter *f);
// Does name match one of the ';'-separated patterns (NULL: all)?
bool ui__fd_match(const char *pats, const char *name);
// The folder's entries: all folders, the files matching pats (NULL: all);
// folders first, then files, each case-insensitive. Hides "mq" at "/". The
// count (free *out with ui__fd_free), or -1 and errno. folders_only: no files.
int ui__fd_read(const char *dir, const char *pats, bool folders_only, ui_fd_entry **out);
void ui__fd_free(ui_fd_entry *e, int n);
// typed (absolute or relative to dir) normalized into out (no ".", "..", "//",
// no trailing "/" except "/"). -1 and ENAMETOOLONG past 255 bytes or n.
int ui__fd_join(const char *dir, const char *typed, char *out, size_t n);
// path's folder into out (at least as long as path); "/" for "/".
void ui__fd_parent(const char *path, char *out);
// "/", "/sys" and below: no saving there.
bool ui__fd_readonly(const char *path);
