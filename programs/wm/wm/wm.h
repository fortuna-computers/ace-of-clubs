// The window manager (tasks 9.0.3, 9.1.1, 9.1.2, 9.1.3): the only program that opens the
// graphics card in GUI mode. Clients (GUI programs, through sdk/wm's
// library) ask it for windows and slots, send it their drawing, and get
// their windows' events from it. doc/wm.md is the client interface;
// .claude/modules/apps/gui.md the design.
//
// wm.c: the card, the main loop, events from the card. wm_clients.c:
// connections, requests, sending to clients, cleanup. wm_windows.c: the
// window table, frames, the desktop and the card's window commands.
// wm_menubar.c: the menu bar and the open menus. wm_popupmenu.c: the
// programs' popup (context) menus. wm_barparts.c: the bar's
// own titles (the Start menu's card, Wi-Fi, the clock). wm_start.c: the
// Start menu's items (launching programs, Quit GUI, Restart, Turn off).
// wm_dialog.c: the WM's own dialogs (confirmations, About). wm_switcher.c:
// the Alt+Tab box. wm_clip.c: the clipboard's store. The plain-C rules (wm_alloc, wm_batch, wm_route,
// wm_menu, wm_theme, wm_startmenu, wm_status, wm_states, wm_shot, wm_lend) are host-tested.
#pragma once

#include <mqueue.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_alloc.h"
#include "wm_batch.h"
#include "wm_menu.h"
#include "wm_proto.h"
#include "wm_route.h"
#include "wm_shot.h"
#include "wm_startmenu.h"
#include "wm_states.h"
#include "wm_status.h"
#include "wm_theme.h"

#define WM_CLIENTS_MAX 15        // 2 queues each, of 32 in the system
#define WM_WINDOWS_MAX 64        // the card's table is smaller (max_windows)
#define WM_BACKLOG 64            // messages a client's full .in waits for
#define WM_HUNG_MS 2000          // .in full this long: the client is hung
#define WM_IMAGE_SLOTS 1024
#define WM_FONT_FIRST 8
#define WM_FONT_SLOTS 8
#define WM_OWN_WINDOWS 4         // the bar, two open menus (or the switcher and a menu) and a dialog: the card's table minus these
#define WM_SELF 255              // the WM's own slot owner (the desktop tile)

typedef struct client client_t;

// The clipboard's bytes (wm_clip.c), shared by reference: a CLIP_SET while
// a CLIP_GET streams doesn't change what that stream sends.
typedef struct {
    int refs;
    uint8_t type;                // WM_CLIP_TEXT
    uint32_t len;
    uint8_t bytes[];
} clip_buf;

typedef struct {
    bool used;
    uint16_t id;
    client_t *owner;
    // The card's rectangle, frame included; while minimized, where it was
    // on screen (the card has it off screen, right of it).
    wm_rect outer;
    FcInsets insets;
    bool popup, motion;
    bool fixed;                  // WM_WINDOW_FIXED: no resizing, no maximize
    bool modal;                  // WM_WINDOW_MODAL: a modal dialog (task 9.2.12a)
    bool double_wanted;          // WM_WINDOW_DOUBLE: the client asked for the card's back buffer
    bool double_pending;         // waiting for the card's memory figures (FC_EV_INFO)
    bool double_on;              // the card has given it the back buffer
    bool frames;                 // WM_WINDOW_FRAMES: "frame shown" events go to its program
    uint16_t owner_id;           // the window this dialog blocks; 0: none
    uint32_t born;               // creation order: an owner's newest dialog is its top
    uint8_t desk;                // its virtual desktop 0..WM_DESKS-1 (task 9.14a)
    uint8_t state;               // WM_STATE_*
    uint8_t unminimize;          // minimized: the state a restore by the user goes back to
    wm_rect normal;              // maximized (also when minimized since): the rectangle a restore gives back
    int8_t pending;              // a WINDOW_STATE that waits for the card's placement; -1: none
    bool told_focus;             // its program was last told it has the focus
    uint8_t background;
    uint32_t close_asked_ms;     // when its program was asked to close; 0: not asked (task 18.5.1)
    uint32_t stamp;              // raise order (stacking after kshell)
    char title[WM_TITLE_MAX + 1];
    wm_menu *menu;               // MENU_SET's menus; NULL: none
} win_t;

struct client {
    bool used;
    uint8_t num;                 // 1-15: slot owner number
    int pid;
    mqd_t out, in;
    wm_batch batch;
    wm_motion_hold motion;
    // Messages waiting for room in a full .in, oldest first.
    uint8_t backlog[WM_BACKLOG][WM_IN_MSGSIZE];
    uint8_t backlog_len[WM_BACKLOG];
    int bl_head, bl_count;
    long full_since;             // ms when .in filled up; 0: not full
    // A CLIP_GET being answered: CLIP_DATA from offset on, then the REPLY.
    struct {
        bool active;
        clip_buf *buf;           // a reference; NULL: the clipboard was empty
        uint32_t offset;
        uint16_t req;
    } clip_out;
    uint32_t dropped;
    uint32_t last_window_ms;     // when it last created a window (task 18.5.1)
    uint32_t serial;             // tells a reused table entry apart
    // Set when a send finds it gone or hung: nothing more goes to it, and
    // clis_service disconnects it (the senders' callers keep its windows).
    const char *doomed;
};

typedef struct {
    uint16_t width, height;
    uint8_t max_windows;         // the card's, root included
} wm_screen_info;

// ---- wm_monitor.c: the system monitor panel on the desktop (task 9.18b) ---
// monitor_setup reads the theme and screen and samples once; the desktop's
// setup then paints (monitor_paint, clipped to a rectangle). monitor_rect is
// the panel's rectangle when shown (the pattern leaves it alone).
void monitor_setup(void);
void monitor_paint(int x, int y, int w, int h);
bool monitor_rect(wm_rect *r);
void monitor_tick(void);
int monitor_timeout(void);   // ms to the next sample, -1 when hidden

// ---- wm_pubip.c: the public IP lookup thread (task 9.18c) -----------------
#define PUBIP_URL_MAX 128
void wm_pubip_set_url(const char *url);        // "" or a non-http URL: lookup off
void wm_pubip_set_connected(bool connected);   // Wi-Fi state, from the 1 s sample
void wm_pubip_get(char out[16]);               // the address, "" while unknown

// ---- wm.c --------------------------------------------------------------
extern bool wm_verbose;
extern bool wm_session;          // -s: started by init (task 9.6), so no Quit GUI
extern wm_screen_info wm_screen_now;
extern uint8_t wm_res_asked;   // the GUI resolution the WM asked the card for (FC_RESOLUTION_*)
extern wm_theme wm_theme_now;

void wm_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void wm_debug(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // -v only
long wm_now_ms(void);

// Card commands, built in a buffer and written whole.
typedef struct {
    uint8_t b[1024];
    size_t n;
} wm_cmd;

void wm_cmd_add(wm_cmd *c, int k);
#define WM_CMD(c, fn, ...) wm_cmd_add(&(c), (fn)((c).b + (c).n, sizeof (c).b - (c).n __VA_OPT__(,) __VA_ARGS__))

// Write n bytes to the card in one write (whole). 0, or -1 (logged).
int wm_card_write(const void *buf, size_t n);
void wm_cmd_flush(wm_cmd *c);

// SYNC: an echo to the card; the REPLY goes out when it comes back.
void wm_sync_request(client_t *c, uint16_t req);

// The card's largest free block, by an info query (waits up to 200 ms,
// handling the events that come meanwhile). -1: no answer.
long wm_card_largest_free(void);

// The card's protocol version, from its last info event.
uint8_t wm_card_protocol(void);

// Full screen (task 9.17d, wm_lend.h): FULLSCREEN from c for window, on or
// off. 0 or an errno (the REPLY's status). While the card is lent, writes
// are dropped and no card events come.
int wm_fullscreen_request(client_t *c, uint16_t window, bool on);
bool wm_card_lent(void);
// c is going: if it holds the card, the card is given back.
void wm_lend_client_gone(client_t *c);

// A window is gone: a pointer grab on it ends.
void wm_window_gone(uint16_t id);

// THEME_RELOAD: read the [wm] and [ui] keys again, redraw everything, tell the clients.
void wm_theme_reload_now(void);

// Quit the GUI at the end of this loop round (Quit GUI, Ctrl+Alt+Backspace).
void wm_quit(void);

// ---- wm_clients.c ------------------------------------------------------
extern client_t wm_clients[WM_CLIENTS_MAX];
extern wm_slots wm_images, wm_fonts;

void cli_hello(const wm_msg *m);
// Handle one message waiting on c's .out. false: c is gone (cleaned up), or
// doomed (clis_service cleans it up).
bool cli_receive(client_t *c);
// Send an event or reply to c, never blocking (backlog, hung timer).
void cli_send(client_t *c, const wm_msg *m);
// A mouse motion for c, merged while c is behind.
void cli_motion(client_t *c, const FcEvent *ev);
// Card event for c (keyboard, mouse, Expose).
void cli_card_event(client_t *c, const FcEvent *ev);
// Flush backlogs and held motions where there's room; disconnect hung and
// doomed clients (the main loop is the one place a send's failure ends a client).
void clis_service(void);
// ms until the nearest hung deadline or motion recheck; -1: none.
int clis_timeout(void);
void cli_disconnect(client_t *c, const char *why);
void clis_disconnect_all(const char *why);
client_t *cli_by_serial(uint32_t serial);
// After the card lost its slots (kshell): LOST to everyone.
void clis_lost(void);
// A screenshot chunk from the card (task 12.3b): forwarded to the SHOT's
// client as SHOT_DATA, then its REPLY after the last one.
void cli_shot_chunk(const FcScreenshotChunk *chunk);
// Whether a screenshot is running (the card can't be lent meanwhile).
bool cli_shot_running(void);
// After a theme reload (the WM has redrawn its parts): THEME_CHANGED to everyone.
void clis_theme_changed(void);
void clis_screen_changed(void);   // WM_SCREEN to every client: the screen size changed

// ---- wm_clip.c (task 9.2.13) ----------------------------------------------
// The clipboard: up to WM_CLIP_MAX bytes of a type (only WM_CLIP_TEXT, valid
// UTF-8), kept until replaced; it outlives the client that set it. Plain C
// (host test test/test_wm_clip.c); the streaming is wm_clients.c's.

// Replace the clipboard with len bytes of type (len 0: empty it). 0, or an
// errno: EFBIG (over WM_CLIP_MAX), EINVAL (another type), EILSEQ (not
// UTF-8), ENOMEM. The clipboard is unchanged on error.
int clip_set(unsigned type, const uint8_t *data, size_t len);
// A new reference to the clipboard, NULL when it is empty; clip_drop ends it.
clip_buf *clip_take(void);
void clip_drop(clip_buf *b);

// ---- wm_windows.c ------------------------------------------------------
extern win_t wm_windows[WM_WINDOWS_MAX];
extern uint16_t wm_focus;        // the focused window (0: the root)

// Put the card in GUI mode with the WM's settings (root color, zones).
void wins_setup(wm_cmd *c);
// The desktop: its tile uploaded and the whole screen painted (at start,
// after kshell, after a theme change).
void desktop_setup(void);
// An Expose of the root: the pattern over that rectangle.
void desktop_exposed(const FcEvent *ev);
// The theme changed: zones, insets, frames and the desktop follow it.
void wins_theme_changed(void);
// The bar's height: windows stay below it.
int wm_bar_h(void);
// A normal window's frame widths, and its frame drawn (the WM's own
// dialogs too). The kinds are also the frame's zone sets (fc_window_zone_set).
enum {
    WM_FRAME_NORMAL,             // move, resize; minimize, maximize and close boxes
    WM_FRAME_FIXED,              // move; minimize and close
    WM_FRAME_MAXIMIZED,          // no frame at all (9.20): the menu bar has the buttons
    WM_FRAME_DIALOG,             // the WM's dialogs: move; close
    WM_FRAME_KINDS,
};
FcInsets wm_frame_insets(void);
void wm_frame_draw(uint16_t id, wm_rect outer, const char *title, bool focused, int kind);
// A free window id, for the WM's own windows too.
uint16_t win_new_id(void);
win_t *win_find(uint16_t id);
// The focused normal window, NULL for none.
win_t *win_focused(void);
// The focused window when it is maximized (not minimized): the menu bar then
// shows its minimize, restore and close buttons (task 9.20); else NULL.
win_t *win_focused_maximized(void);
// The glyphs of the title boxes and of those buttons, in a k x k outline at
// (x0, y0).
enum { WM_GLYPH_CLOSE, WM_GLYPH_MINIMIZE, WM_GLYPH_MAXIMIZE, WM_GLYPH_RESTORE };
void wm_box_glyph(wm_cmd *c, int glyph, int x0, int y0, int k, uint8_t color);
// The window w's frame-box actions (the frame's boxes and the bar's buttons).
void win_close_asked(win_t *w);
// WINDOW_CREATE: the new window's id, or a negative errno.
int win_create(client_t *owner, const wm_msg *m);
// After the create's REPLY: GEOMETRY, when the geometry is known already
// (otherwise it follows the card's FC_EV_CONFIGURED).
void win_announce(win_t *w);
void win_destroy(win_t *w);
// The client part on screen.
wm_rect win_client(const win_t *w);
void win_configure(win_t *w, wm_rect client);
void win_set_title(win_t *w, const char *title);
void win_set_motion(win_t *w, bool on);
int win_count(const client_t *owner);
// Card events about windows.
void win_configured(uint16_t id, wm_rect outer);

// The card's info arrived: windows waiting for a back buffer (WM_WINDOW_DOUBLE)
// get it when the figures allow, else their program an ENOMEM error (task 9.17f1).
// Returns the card memory left, for the WM popups (bar_card_info).
uint32_t wins_card_info(const FcInfo *info);

// A "frame shown" event: to the window's program when it asked (WM_WINDOW_FRAMES).
void win_frame_shown(const FcEvent *ev);
void win_resize_requested(uint16_t id, wm_rect outer);
void win_frame_button(const FcEvent *ev);
// A double click (its second press) on a window's frame part, at (x, y) in
// frame coordinates: on the title bar it maximizes or restores, as the
// maximize box does. Returns whether it was on the title bar (the press
// and its release are then the WM's).
bool win_title_double_click(uint16_t id, int x, int y);
void win_focus_changed(uint16_t now, uint16_t previous);
void win_frame_exposed(uint16_t id);
void win_raised(uint16_t id);
// A state for a normal window, by the user or its program (WINDOW_STATE):
// the card, GEOMETRY when the client part moved, then STATE. Nothing when
// it is in that state already.
void win_set_state(win_t *w, uint8_t state);
// WINDOW_STATE: applied, or kept until the card has placed the window.
void win_request_state(win_t *w, uint8_t state);
// The user picked w (the Windows menu, Alt+Tab): restored if minimized (to
// the state it had), raised and focused (its top, when blocked).
void win_activate(win_t *w);
// The current desktop (task 9.14a); a window of another one is off screen.
int desk_now(void);
bool win_hidden(const win_t *w);
// Switch to desktop n (0..WM_DESKS-1), or move w's chain to it.
void desk_switch(int n);
// The bar redraws its desktop cells (after desk_switch, task 9.14b).
void bar_desks_changed(void);
// A window was created or destroyed: the bar redraws when its window count changed.
void bar_windows_changed(void);
void desk_move(win_t *w, int n);
// Modal dialogs (task 9.2.12a; doc/wm.md "Modal windows"). w owns a
// dialog (it is blocked); the last dialog of w's chain (w itself when it
// owns none); the window at the bottom of w's chain (w when not owned).
bool win_blocked(const win_t *w);
win_t *win_top(win_t *w);
win_t *win_root(win_t *w);
// The normal windows, most recently focused first (minimized ones last).
const wm_mru *wins_mru(void);
// w's name in the Windows menu and the switcher: its title ("Window 5"
// when it has none), in brackets while minimized, cut to fit size and
// WM_MENU_LABEL_MAX bytes.
void win_label(const win_t *w, char *buf, size_t size);
// The grab's motion: on for every window, or each back to its own flag.
void wins_motion_all(bool on);
// kshell emptied the card: GUI mode again, every window as it was.
void wins_recreate(void);
void wins_screen_changed(void);   // the screen size changed: fit every window to it (16.46c)
// wm_origin_fn for wm_grab_route.
bool win_origin(void *ctx, uint16_t window, FcPart part, int *x, int *y);

// ---- wm_menubar.c ------------------------------------------------------
// The menu bar along the top and the open drop-down and submenu: popups of
// the WM's own, above the clients' windows.

// Create the bar (at start, and after kshell emptied the card).
void bar_setup(void);
// One of the bar's windows (the bar, an open menu).
bool bar_owns(uint16_t id);
void bar_close_why(const char *why);
#define bar_close() bar_close_why(__func__)   // the caller is logged under -v (16.29)
void bar_mouse(const FcEvent *ev);
// A mouse event outside the bar and menus: true for a press that closed
// them (it then goes nowhere).
bool bar_press_outside(const FcEvent *ev);
void bar_exposed(uint16_t id);
// A key press: true when the menus took it (F10, an open menu's keys, a
// shortcut of the focused window's menus).
bool bar_key(const FcEvent *ev);
// The focus moved, or w's menus are about to change or go: the bar follows.
void bar_focus_changed(void);
// A window's state changed: the bar shows or hides the maximized window's
// buttons when that is what changed.
void bar_state_changed(void);
void bar_menus_changing(const win_t *w);
void bar_menus_changed(const win_t *w);
// A client popup appeared: the open menus go back on top.
void bar_raise(void);
// The theme changed: the bar's size and look follow.
void bar_theme_changed(void);
// ms until bar_tick is due (the clock's next minute, the Wi-Fi poll).
int bar_timeout(void);
// Redraw the clock when its text changed, follow the Wi-Fi status.
void bar_tick(void);
// Shared with wm_popupmenu.c: the menus' metrics from the theme; a popup
// window of the WM's (0: no id left, logged) and its end (*id then 0); a
// drop-down or submenu l of m drawn in window id, highlighting item (and
// mark, a parent whose submenu is open).
wm_menu_metrics bar_metrics(void);
uint16_t bar_create_popup(wm_rect r, uint8_t background);
void bar_destroy_popup(uint16_t *id);
// Back buffers of the WM's popups (16.28b): the info answer's memory goes to
// the popups still waiting (returns what is left); a buffered popup's draw
// ends with bar_present (a swap) and is always whole.
uint32_t bar_card_info(uint32_t avail, uint32_t largest);
bool bar_buffered(uint16_t id);
void bar_present(wm_cmd *c, uint16_t id);
void bar_draw_list(uint16_t id, const wm_menu *m, const wm_menu_list *l, int item, int mark);
// A popup's cleared background, border, bevel and shadow, w x h without the
// shadow (in the target window already set in c).
void bar_draw_frame(wm_cmd *c, int w, int h);

// ---- wm_calview.c ------------------------------------------------------
// The calendar under the bar's clock (task 9.4b): the open clock title's
// drop-down, drawn and run by the WM (rules: wm_calendar.c). The bar owns
// its window; these are its drawing and input.
// Start on the current month; the popup's rectangle for a clock title at
// title_x.
wm_rect calview_open(int title_x, const wm_menu_metrics *mx);
// Draw it all in window id (also "The clock is not set" when it isn't).
void calview_draw(uint16_t id);
// A press at the popup's (x, y), or Left/Right/Home: true when the month
// changed (draw again).
bool calview_click(int x, int y);
bool calview_key(uint8_t hid);
// Once a second: the time line, or all of it when the day or the clock's
// state changed.
void calview_tick(uint16_t id);

// ---- wm_volview.c ------------------------------------------------------
// The volume drop-down under the bar's speaker icon (task 11.8b): a master
// volume slider and the Speaker line, drawn and run by the WM (rules:
// wm_volume.c). The bar owns its window; these are its drawing and input.
// Each input function returns true when the popup must be drawn again;
// volview_changed() then tells whether the volume or speaker changed (the
// bar's icon follows at once).
wm_rect volview_open(int title_x, const wm_menu_metrics *mx);
void volview_draw(uint16_t id);
bool volview_press(int x, int y);
bool volview_motion(int x, int y, uint8_t buttons);
bool volview_release(void);
bool volview_key(uint8_t hid);
bool volview_changed(void);

// ---- wm_popupmenu.c ----------------------------------------------------
// The popup (context) menu a program asks for (MENU_POPUP, task 9.2.9): the
// bar's drop-down and submenu, at a point, run by wm_menu.h's rules. One
// at a time, and never with the bar's menus open; MENU_POPUP_DONE tells
// its program when it closes.

// Open m (wm_menu_popup_parse's, now owned) for window w at screen (x, y):
// the one open closes first (DONE, not picked), the bar's menus too.
void pmenu_open(win_t *w, wm_menu *m, int x, int y);
bool pmenu_owns(uint16_t id);
// Closed without a pick (DONE picked 0): Esc, Alt+Tab, the bar opening, the
// theme changing.
void pmenu_close(void);
void pmenu_mouse(const FcEvent *ev);
// A mouse event on its windows moved to the screen's (window 0).
void pmenu_to_screen(FcEvent *ev);
// A mouse event outside the popup menu: true for a press that closed it (it
// then goes nowhere).
bool pmenu_press_outside(const FcEvent *ev);
void pmenu_exposed(uint16_t id);
// A key press while it is open: true when it took it (every key but F10,
// which closes it and goes on to the bar).
bool pmenu_key(const FcEvent *ev);
// w is being destroyed (no DONE: it is gone) or minimized (DONE picked 0).
void pmenu_window_going(const win_t *w, bool destroyed);
// A client popup appeared: the open menus go back on top.
void pmenu_raise(void);
// kshell emptied the card: the menu is gone (DONE picked 0).
void pmenu_lost(void);

// ---- wm_barparts.c -----------------------------------------------------
// The bar's own titles, each a small menu of the WM's joined with the
// focused window's (wm_menu_join): the Start menu at the left (an Ace of
// Clubs card image), the Windows icon (the window list, task 9.1.3), the
// Wi-Fi icon and the clock flush right.
enum { PART_START, PART_PROGRAM, PART_WINDOWS, PART_WIFI, PART_VOLUME, PART_CLOCK, PARTS };

// The Ace image uploaded (at start, and after kshell emptied the slots).
void parts_setup(void);
// The desktop cells "1".."4" (task 9.14b): not a menu, so no part; the bar
// puts them left of its right titles. Width of all four; drawing at x; the
// cell a bar x (relative to the cells' start) falls in, or -1.
int parts_desks_w(void);
void parts_draw_desks(wm_cmd *c, int x, int h, const wm_bar_colors *bc);
int parts_desk_at(int dx);
// A part's menu (NULL for PART_PROGRAM, or when it couldn't be built).
const wm_menu *parts_menu(int part);
// Build a part again: Start rereads start.menu, Windows lists the windows,
// the clock takes the time, Wi-Fi its status.
void parts_refresh(int part);
// A WM title's width in the bar, and the title drawn there (x, w: its
// place; h: the bar's height; open: highlighted).
int parts_title_w(int part);
// The Windows icon shows a window count that is not the current one.
bool parts_windows_stale(void);
void parts_draw_title(wm_cmd *c, int part, int x, int w, int h, bool open,
                      const wm_bar_colors *bc);
// An item of a WM part picked.
void parts_pick(int part, uint16_t id);
// A WM menu from items (checked by wm_menu_parse; NULL when refused, with
// what named in the log line).
wm_menu *parts_menu_of(const wm_menu_item *items, int n, const char *what);
// ms until the clock or the Wi-Fi poll needs parts_tick; then whether the
// bar must be drawn again (*wifi: the Wi-Fi part changed).
int parts_timeout(void);
bool parts_tick(bool *wifi);
// Read the volume and speaker now (the volume drop-down changed them); true
// when the bar's icon changes.
bool parts_volume_poll(void);

// ---- wm_start.c --------------------------------------------------------
// The Start menu read from /sys/etc/start.menu and /sd/etc/start.menu
// (NULL: no memory, logged).
wm_menu *start_menu_read(void);
// A Start menu item picked.
void start_pick(uint16_t id);
// Open the program at path for the bar (Wi-Fi > Configure...): the window of
// the copy this launched before, raised, if it still runs; else start one.
void start_open_app(const char *path);
#define WM_WIFI_APP "/sys/wm/wificonf"
// Reap the programs the Start menu launched that ended (logged).
void start_reap(void);
// End the programs it launched that still run (the GUI quits).
void start_end_all(void);
// Start the screen saver program called name (wm_saver.h): its pid, or -1
// (logged, no dialog).
int start_screensaver(const char *name);
// A launched program ended (wm.c: the saver's rules take it from here).
void wm_saver_gone(int pid);

// ---- wm_switcher.c -----------------------------------------------------
// Alt+Tab (wm_states.h's rules): a box of the WM's in the middle of the
// screen listing the windows while Alt is held.

// A key the escape keys let through: true when the switcher took it (a
// press: its release is kept too).
bool switcher_key(const FcEvent *ev);
bool switcher_owns(uint16_t id);
void switcher_exposed(uint16_t id);
// Closed without a pick (the theme changed); kshell emptied the card (lost).
void switcher_close(void);
void switcher_lost(void);

// ---- wm_dialog.c -------------------------------------------------------
// One WM dialog at a time: a framed normal window, centered, with a title,
// message lines and the buttons [cancel] [ok] (either may be NULL: none).
// Enter and ok confirm (on_ok is called, when not NULL), Esc, cancel and
// the close box close it. A request while one is open is ignored (false).
// image_slot >= 0: the card image in that slot (image_w x image_h) is drawn
// left of the text; the caller uploads it first.
bool dialog_open(const char *title, const char *const lines[], int n, const char *cancel,
                 const char *ok, void (*on_ok)(void), uint16_t image_w, uint16_t image_h,
                 int image_slot);
bool dialog_owns(uint16_t id);
void dialog_exposed(const FcEvent *ev);
void dialog_mouse(const FcEvent *ev);
void dialog_key(const FcEvent *ev);
void dialog_frame_button(const FcEvent *ev);
void dialog_configured(uint16_t id, wm_rect outer);
void dialog_focus_changed(void);
// kshell emptied the card: the dialog is gone (cancelled).
void dialog_lost(void);
// The theme changed: the dialog closes (cancelled).
void dialog_close(void);
