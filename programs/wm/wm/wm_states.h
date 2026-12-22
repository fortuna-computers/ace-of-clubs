// Window states' rules (task 9.1.3), apart from the WM's I/O: the
// most-recently-used order of the normal windows, the Alt+Tab switcher's
// keys, the rectangles of maximize and restore, and modal dialogs' place
// and chain (task 9.2.12a). Plain C, host-tested
// (test/test_wm_states.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_proto.h"

// ---- Most recently used -------------------------------------------------
// The normal windows, last focused first. The focus goes back to the first
// visible one when the focused window is minimized or destroyed; the
// switcher lists them in this order.

#define WM_MRU_MAX 64

typedef struct {
    int n;
    uint16_t ids[WM_MRU_MAX];
} wm_mru;

// id to the front (it got the focus; a new window), or to the back (it was
// minimized), added when it isn't there.
void wm_mru_front(wm_mru *m, uint16_t id);
void wm_mru_back(wm_mru *m, uint16_t id);
void wm_mru_remove(wm_mru *m, uint16_t id);
// The first window ok accepts (a visible one); 0: none.
uint16_t wm_mru_first(const wm_mru *m, bool (*ok)(void *ctx, uint16_t id), void *ctx);

// ---- The Alt+Tab switcher -------------------------------------------------
// Alt+Tab (or Alt+Shift+Tab) opens it on the windows in MRU order, the
// previous window chosen (the last one for Shift); while it is open, Tab
// and Down move down, Shift+Tab and Up move up (both wrap), Esc cancels,
// and releasing either Alt key picks the chosen window. With fewer than two
// windows Alt+Tab does nothing. Every other key pressed while it is open is
// swallowed.

#define WM_SWITCH_ROWS 12          // rows shown; the list scrolls (provisional)
#define WM_SWITCH_MAX WM_MRU_MAX

#define WM_HID_LEFT_ALT 0xE2
#define WM_HID_RIGHT_ALT 0xE6

typedef struct {
    bool open;
    int n;
    uint16_t ids[WM_SWITCH_MAX];   // the windows when it opened, MRU order
    int choice;                    // the highlighted row
    int top;                       // the first row shown
} wm_switch;

typedef enum {
    WM_SWITCH_PASS,                // not the switcher's: the key goes on
    WM_SWITCH_TAKEN,               // the switcher's (swallowed), nothing to show
    WM_SWITCH_OPENED,
    WM_SWITCH_MOVED,
    WM_SWITCH_CHOSEN,              // closed: ids[choice] picked
    WM_SWITCH_CANCELLED,           // closed: nothing picked
} wm_switch_action;

// A key event. mru: the normal windows now (n), most recent first; focused:
// the focused window (the choice starts after it when it is the first).
// Releases are never taken: an Alt release that ends the switcher still
// goes on to the window its press went to.
wm_switch_action wm_switch_key(wm_switch *s, const FcEvent *ev, const uint16_t *mru, int n,
                               uint16_t focused);

// Close it without a pick (a window it lists went, kshell, the theme).
void wm_switch_cancel(wm_switch *s);

// ---- Maximize and restore -------------------------------------------------

// The screen below the bar: a maximized window's outer rectangle.
wm_rect wm_work_area(int screen_w, int screen_h, int bar_h);

// A maximized window has no frame (task 9.20; the menu bar is its title bar),
// nor does a minimized one that a restore gives back as maximized.
bool wm_state_frameless(uint8_t state, uint8_t unminimize);

// The outer rectangle with the same client part inside new insets, its top
// kept at or below the bar (a font change: the frame grows or shrinks
// around the client part).
wm_rect wm_reframe(wm_rect outer, FcInsets old, FcInsets now, int bar_h);

// The title bar of a frame outer_w wide, for a double click there (task
// 9.2.15b): whether (x, y), in frame coordinates, is inside the move
// zone's rectangle (wm_windows.c's zone sets: edge in from the left and
// top, title_h high, left of the boxes (boxes_w wide at the right) and
// of the shadow). A maximized frame has no move zone but the same
// title bar.
bool wm_on_title(int outer_w, int x, int y, int edge, int title_h, int shadow_w, int boxes_w);

// Where a newly placed window goes (18.19.1): outer moved left and up just
// enough to end inside work, never past its left or top edge; the size is
// kept. The card's cascade runs a wide window off the screen.
wm_rect wm_fit(wm_rect outer, wm_rect work);

// ---- Modal dialogs (task 9.2.12a) -----------------------------------------

// Where a dialog's outer rectangle (w x h) goes: centered over the outer
// rectangle over, then moved inside work (its right and bottom edges
// first, so one bigger than work goes to work's top-left corner).
wm_rect wm_center_over(wm_rect over, int w, int h, wm_rect work);

// The top of id's chain: the newest dialog it owns (dialog_of; 0: none),
// then that one's, and so on; id itself when it owns none. Stops after
// WM_MRU_MAX steps (a cycle can't happen, but a bug must not hang the WM).
uint16_t wm_modal_top(uint16_t id, uint16_t (*dialog_of)(void *ctx, uint16_t id), void *ctx);

// ---- Force close (task 18.5.1) ---------------------------------------------

// Whether a close request now, on a window already asked to close at `asked`
// (ms; 0: never), kills its program: the first request is at least
// WM_FORCE_CLOSE_MS old and the program opened no window since (a "Save
// changes?" dialog is an answer, not a hang).
#define WM_FORCE_CLOSE_MS 1000
bool win_force_close(uint32_t now, uint32_t asked, uint32_t last_window);
