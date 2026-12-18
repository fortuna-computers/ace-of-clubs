// The window manager's client library (tasks 9.0.3, 9.1.1, 9.1.3, 9.2.1, 12.3b, 9.17d): what a GUI program
// uses to get windows, draw in them and receive their input, all through
// the window manager (programs/wm/wm, which must be running). doc/wm.md is the
// full description. Compiled into each program (ACE_WM_CLIENT in the SDK's
// ace.mk / ace-program.cmake).
//
// Drawing is the graphics card's own command bytes, built with
// <fortuna_client.h> (fc_line, fc_text...), sent with wm_draw for one
// window's client part, in that part's coordinates. Events are the card's
// (keyboard, mouse, Expose, already for the program's own windows) and the
// WM's (geometry, focus, close requested...).
//
// One connection per process; not thread-safe. Calls return -1 and set
// errno on failure; ECONNRESET means the WM is gone or dropped this program
// (it then must wm_disconnect, and may wm_connect again).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_proto.h"

// Marks the program as a window program: File Manager then runs it without a
// terminal. sdk/ui and sdk/game write it for their programs; a program on the
// raw client writes it once at file scope. It is a weak global (not static)
// because the xtensa GCC ignores `retain`: programs are shared objects, and
// --gc-sections keeps what they export (several uses in one program merge).
#define WM_GUI_PROGRAM() \
    __attribute__((used, weak, section(".ace.gui"))) const unsigned char ace_gui_mark = 1

// The screen, from the WM's WELCOME.
typedef struct {
    uint16_t width, height;
    uint8_t max_windows;   // all programs' windows together: the card's, less the root and 4 for the WM's bar, menus and dialog
} wm_info;

// A window to create (wm_window_create). Fields left out of a designated
// initializer are 0, which for x and y is a position: set both to
// WM_PLACE_AUTO to let the WM place the window.
typedef struct {
    int x, y;              // client part's corner on screen; both WM_PLACE_AUTO: the WM places it
    int w, h;              // client part's size; both 0: a default size
    uint8_t background;    // color the card fills exposed areas with; FC_BACKGROUND_NONE: none
    bool motion;           // mouse-motion events from the start
    bool double_buffer;    // the card's back buffer (WM_WINDOW_DOUBLE; ENOMEM error event if no memory)
    bool frames;           // WM_EV_FRAME after each fc_swap_window (WM_WINDOW_FRAMES)
    bool popup;            // a popup (menu, tooltip): no frame, above normal windows, never focused
    bool fixed;            // no resizing and no maximize (dialogs)
    const char *title;     // up to WM_TITLE_MAX bytes of UTF-8; NULL: none
    bool modal;            // a modal dialog (task 9.2.12): blocks owner until it goes
    int owner;             // the modal dialog's owner, one of this program's windows; 0: none
} wm_window_spec;

typedef enum {
    WM_EV_CARD = 1,          // card: keyboard, mouse button or motion, Expose (client part)
    WM_EV_GEOMETRY,          // geometry: the client part on screen (after create, move, resize)
    WM_EV_FOCUS,             // focus_in: the window got (true) or lost (false) the keyboard
    WM_EV_CLOSE_REQUESTED,   // the user clicked the window's close box
    WM_EV_LOST,              // the card's images and fonts are gone (kshell): upload them again
    WM_EV_POPUP_OUTSIDE,     // a press outside this program's popups (window: the popup)
    WM_EV_ERROR,             // error: a request without a reply failed
    WM_EV_MENU,              // menu: the user picked a menu item (or its shortcut)
    WM_EV_STATE,             // state: the window was minimized, maximized or restored
    WM_EV_THEME_CHANGED,     // the theme was reloaded: wm_theme_get again
    WM_EV_MENU_POPUP_DONE,   // popup_done: a popup menu (wm_menu_popup) closed
    WM_EV_FRAME,             // frame: a swap (fc_swap_window) of a WM_WINDOW_FRAMES window is on screen
    WM_EV_SCREEN,            // the screen's size changed: wm_screen() has the new one
} wm_event_type;

typedef struct {
    wm_event_type type;
    uint16_t window;         // the window it is about (0 for LOST, and for errors about slots)
    union {
        FcEvent card;
        wm_rect geometry;
        bool focus_in;
        struct {
            int err;             // errno value: EPERM (not yours), EINVAL (unknown)...
            uint8_t msg_type;    // the failed message (wm_proto.h's WM_*)
            uint16_t id;         // its window or slot
        } error;
        struct {
            uint16_t window;     // the window whose menus it is
            uint16_t id;         // the item's id (wm_menu_item.id)
        } menu;
        struct {
            uint16_t window;     // the window it opened on
            bool picked;         // an item was picked (else dismissed)
            uint16_t id;         // the item's id, when picked
        } popup_done;
        struct {
            uint16_t window;
            uint8_t state;       // WM_STATE_NORMAL, WM_STATE_MINIMIZED, WM_STATE_MAXIMIZED
        } state;
        struct {
            uint16_t window;
            uint16_t vsync;      // the card's VSync count (low 16 bits) of the swap
        } frame;
    };
} wm_event;

// wm_list's items.
typedef struct {
    int pid;
    bool self;               // this program's own connection
    int windows, images, fonts;
    int in_fill;             // messages waiting in its .in queue
    unsigned merged;         // mouse motions merged (it fell behind)
    unsigned dropped;        // messages refused or dropped
} wm_client_info;

typedef struct {
    int id;
    int owner;               // its client's pid
    wm_rect r;               // client part on screen
    bool popup, focused, motion;
    bool menus;              // it has menus (wm_menu_set)
    bool minimized, maximized, fixed;
    bool modal;              // a modal dialog
    int owner_window;        // the dialog's owner window; 0: none
    char title[WM_LIST_TITLE_MAX + 1];
} wm_window_info;

// Connect to the WM. 0, or -1 and errno: ENOENT (no WM), EPROTO (another
// protocol version), EISCONN (already connected), ETIMEDOUT (no answer in
// 1 s), ECONNREFUSED (the WM has no room), EEXIST (queues of a stale
// process with this pid).
int wm_connect(void);

// Close the connection; the WM destroys this program's windows and frees
// its slots.
void wm_disconnect(void);

// The queue events arrive on, for poll() (POLLIN; POLLHUP: the WM is gone).
// Events can already be queued (read while waiting for a reply): drain
// wm_event_next(ev, 0) before polling.
// -1 when not connected.
int wm_fd(void);

// The screen; NULL when not connected.
const wm_info *wm_screen(void);

// A new window: its id, or -1 and errno (EINVAL: a bad spec; ENOSPC: the
// card's window table is full). GEOMETRY and then Exposes follow.
// A modal dialog with an owner (doc/wm.md "Modal windows") blocks it: the
// WM centers it over the owner and keeps the owner's focus and clicks for
// it. EINVAL also for an owner without modal, a popup or unknown owner,
// modal with popup; EPERM: another program's owner.
int wm_window_create(const wm_window_spec *spec);
int wm_window_destroy(int win);
// Move or resize the client part (the WM decides; a GEOMETRY follows when
// the geometry changed).
int wm_window_configure(int win, int x, int y, int w, int h);
int wm_window_title(int win, const char *title);
int wm_window_motion(int win, bool on);
// Ask for a state of the program's own normal window (task 9.1.3):
// WM_STATE_NORMAL (restore), WM_STATE_MINIMIZED or WM_STATE_MAXIMIZED.
// Asynchronous: WM_EV_STATE follows the change (after the GEOMETRY it
// causes), nothing when the window is in that state already; a refusal
// comes as WM_EV_ERROR (EINVAL: a popup, an unknown state, or maximized for
// a fixed window; EPERM: another program's window).
int wm_window_state(uint16_t win, uint8_t state);

// Draw: whole fc_* commands for win's client part, up to WM_BATCH_MAX bytes
// (EMSGSIZE above). They reach the card together, never mixed with another
// program's. Blocks while the WM is behind (the link is the limit).
int wm_draw(int win, const void *fc_bytes, size_t n);

// Card slots for this program's images (0-1023) and fonts (8-15): the slot,
// or -1 and errno (ENOSPC: none free).
int wm_image_alloc(void);
int wm_image_free(int slot);
int wm_font_alloc(void);
int wm_font_free(int slot);

// Upload an FVB image or FVF font file into an owned slot (by the slot's
// kind), replacing what it held. Waits for the WM's answer: 0, or -1 and
// errno (EPERM: not yours; ENOMEM: the card has no room; EMSGSIZE).
int wm_upload(int slot, const void *file, size_t n);

// Menus (task 9.1.1): the WM shows the focused window's menus in its menu
// bar and sends WM_EV_MENU when an item is picked, by the mouse, the
// keyboard (F10) or the item's shortcut. items is the whole set (wm_menu_item
// in wm_proto.h: titles at depth 0, their items at 1, submenu items at 2);
// it replaces the window's menus, n 0 removes them. Asynchronous: a bad set
// comes back as WM_EV_ERROR (EINVAL, the WM's log says which rule; EPERM:
// another program's window). EMSGSIZE: the set doesn't fit one message
// (8 KB, about 200 items of 30-byte labels).
int wm_menu_set(uint16_t win, const wm_menu_item *items, size_t n);

// A popup (context) menu (task 9.2.9): the WM opens its own drop-down with
// items at (x, y) in win's client coordinates and runs it (its look, keys
// and mouse rules are the menu bar's). items have no titles: depth 0 an
// item, 1 a submenu item; shortcuts are shown but not bound. Asynchronous:
// WM_EV_MENU_POPUP_DONE follows when it closes, picked or not (none when
// win is destroyed meanwhile). One at a time: a new one closes the open
// one (its DONE, not picked, comes first). A refusal comes as WM_EV_ERROR
// (EINVAL: unknown or minimized window, a bad set; EPERM: another
// program's window). EMSGSIZE: the set doesn't fit one message.
int wm_menu_popup(uint16_t win, int x, int y, const wm_menu_item *items, size_t n);

// Make the WM reread its theme (the [wm] and [ui] settings) and redraw.
// Asynchronous; every client then gets WM_EV_THEME_CHANGED.
int wm_theme_reload(void);

// The theme's colors by role (wm_color_role in wm_proto.h; task 9.2.1):
// the WM's table into colors, up to max of them. Returns how many the WM
// sent (it may be fewer than WM_COLOR_COUNT: an older WM; the caller keeps
// its own defaults for the rest), or -1 and errno.
int wm_theme_get(uint8_t *colors, int max);

// The clipboard (task 9.2.13; doc/wm.md "Clipboard"), kept by the WM; it
// outlives the program that set it. Replace it with n bytes of the given
// type (WM_CLIP_TEXT: UTF-8 text, the only one now); n 0 clears it. 0, or
// -1 and errno (EFBIG: over WM_CLIP_MAX = 65536; EINVAL: another type;
// EILSEQ: not UTF-8).
int wm_clip_set(uint8_t type, const void *data, size_t n);
// The clipboard: malloc'd, n bytes plus a NUL; the caller frees. Empty:
// a 1-byte buffer "" with *n 0 and *type 0. NULL and errno on error.
void *wm_clip_get(uint8_t *type, size_t *n);

// A screenshot (task 12.3b; doc/wm.md "Screenshots"): the card's picture of
// the whole screen (what = WM_SHOT_SCREEN) or of the focused window, frame
// included (WM_SHOT_WINDOW), as the monitor shows it, without the pointer.
// The picture is an FVB file (the card's image format), passed to sink in
// order, a piece at a time (up to WM_SHOT_DATA_MAX bytes each). 0, or -1
// and errno: ENOENT (no focused window), ENOTSUP (the card is too old),
// EBUSY (another program's shot is running), EIO (the card sent no
// picture), EINVAL (an unknown what). After an error, sink may have had
// part of a file.
typedef void (*wm_shot_sink)(void *ctx, const uint8_t *bytes, size_t len);
int wm_shot(uint8_t what, wm_shot_sink sink, void *ctx);

// Full screen (task 9.17d; doc/developer/gui/wm-client.md "Full screen"):
// borrow the graphics card from the WM for win, the program's focused
// window (on), or give it back (off). After on, the program owns the card:
// it opens it itself with ace_gpu_open(ACE_GPU_EVENTS) (the WM has closed
// its events fd) and may switch its mode; the WM draws nothing and other
// programs' drawing is dropped. Before off, the program closes every gpu
// fd it opened; then the WM takes the card back to GUI mode and every
// program gets WM_EV_LOST. Exiting or disconnecting while holding the card
// counts as off. The connection stays: other WM events may still come
// (none from the card). 0, or -1 and errno: EPERM (win isn't the
// program's or doesn't have the focus), EBUSY (the card is lent already,
// to this program too, or a screenshot runs), EINVAL (off while not
// holding the card), EIO (the WM couldn't keep the card meanwhile;
// nothing changed).
int wm_fullscreen(int win, bool on);

// Wait until everything sent so far has reached the card.
int wm_sync(void);

// The WM's clients and windows (for `wm list` and tests). The arrays are
// filled up to nc and nw items; *clients and *windows get the full counts.
// 0, or -1 and errno.
int wm_list(wm_client_info *c, int nc, int *clients, wm_window_info *w, int nw, int *windows);

// The next event: 1 (*ev filled), 0 (none in timeout_ms; -1 waits forever),
// or -1 and errno (ECONNRESET: the WM is gone or dropped this program).
int wm_event_next(wm_event *ev, int timeout_ms);
