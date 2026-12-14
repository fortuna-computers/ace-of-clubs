// The window manager's input rules, apart from its I/O: mouse-motion
// merging for a client that falls behind, the pointer grab, and the escape
// keys the WM keeps. Plain C, host-tested (test/test_wm_parts.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fortuna_client.h"

// ---- Motion merging ---------------------------------------------------
// A message already in a client's queue can't be changed, so the WM merges
// motion before sending: while the client's .in holds WM_MERGE_AT messages
// or more, a motion is held instead (one per client, a newer one replacing
// it, relative movement summed), and goes out once there's room again, and
// always before any other event for that client.

#define WM_MERGE_AT 48   // of WM_IN_MAXMSG (provisional)

typedef struct {
    bool held;
    FcEvent ev;
    uint32_t merged;   // motions folded into a later one, ever
} wm_motion_hold;

// A motion for a client whose .in holds fill messages: true, send it now;
// false, it is held.
bool wm_motion_offer(wm_motion_hold *h, const FcEvent *ev, int fill);

// The held motion, taken: true and *out when there was one.
bool wm_motion_take(wm_motion_hold *h, FcEvent *out);

// ---- Pointer grab -----------------------------------------------------
// From a press in a window's client part until every button is up, all
// mouse events go to that window, in its client coordinates (as X11's
// implicit grab). Frame presses start none: the card drags there itself.

typedef struct {
    bool active;
    uint16_t window;
    uint8_t buttons;   // held, bit n = button n
} wm_grab;

// The screen position of a window part's (0, 0); false when the window is
// unknown.
typedef bool (*wm_origin_fn)(void *ctx, uint16_t window, FcPart part, int *x, int *y);

enum {
    WM_ROUTE_DELIVER = 1,   // *out goes to its window's owner
    WM_ROUTE_STARTED = 2,   // a grab began (on out->window)
    WM_ROUTE_ENDED = 4,     // the grab ended
};

// Route a mouse button or motion event. Returns WM_ROUTE_* bits; without
// DELIVER the event is the WM's (a frame, the root) or for no one.
int wm_grab_route(wm_grab *g, const FcEvent *ev, wm_origin_fn origin, void *ctx, FcEvent *out);

// window is gone: a grab on it ends. Returns whether one did.
bool wm_grab_window_gone(wm_grab *g, uint16_t window);

// ---- Escape keys ------------------------------------------------------
// Ctrl+Alt+Backspace quits the WM; Ctrl+Alt+W disconnects the client of the
// focused window. Neither the press nor its release is forwarded.

#define WM_HID_BACKSPACE 0x2A
#define WM_HID_W 0x1A

typedef enum {
    WM_KEY_FORWARD,
    WM_KEY_SWALLOW,      // the release of a kept press
    WM_KEY_QUIT,
    WM_KEY_DISCONNECT,
} wm_key_action;

typedef struct {
    uint8_t kept[4];     // key codes whose release is kept too
    int n;
} wm_keys;

wm_key_action wm_keys_filter(wm_keys *k, const FcEvent *ev);

// A press the WM took for itself (F10, a menu shortcut, a key for an open
// menu): its release is kept too.
void wm_keys_keep(wm_keys *k, uint8_t hid);

// ---- Key repeat ---------------------------------------------------------
// In GUI mode the card sends one press and one release per key, so the WM
// repeats: the last pressed key (not a modifier or a lock key) repeats after
// a delay and then at a fixed rate, like the card does in terminal mode. It
// stops on that key's release, on another key's press, and when a modifier
// goes down or up (so a stale Ctrl or Shift is never repeated).

#define WM_REPEAT_DELAY_MS 500
#define WM_REPEAT_PERIOD_MS 33   // about 30 per second

typedef struct {
    bool active;
    FcEvent ev;          // the pressed key being repeated
    long next;           // when the next repeat is due (ms)
} wm_repeat;

// Every keyboard event the card sends, with the time it came.
void wm_repeat_event(wm_repeat *r, const FcEvent *ev, long now);

// Stop at once (the WM took the key for itself in a way that must not repeat).
void wm_repeat_stop(wm_repeat *r);

// Ms until the next repeat is due (0 when late), -1 when none is pending.
int wm_repeat_timeout(const wm_repeat *r, long now);

// A repeat due now: true and the press event to deliver, once per call.
bool wm_repeat_due(wm_repeat *r, long now, FcEvent *out);
