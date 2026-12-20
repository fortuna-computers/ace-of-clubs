// A fake window manager for the widget library's host tests
// (ui_backend.h): it records what the library asks for as readable lines
// in a log, decodes draw batches, and lets a test inject events and move
// the clock.
//
// Log lines: "create 1 200x100 bg15 fixed \"title\"" (a dialog: "... fixed
// owner 1 modal \"title\""), "destroy 1",
// "title 1 \"x\"", "popup 2 10,20 100x50 bg15", "menu 1 3", "menu popup 1 10,20 3",
// "menu item 1 f0x2 \"Cut\"" (each item of a menu popup: id, flags, label),
// "batch 1" (then its commands:
// "clip 10,10 40x20", "rect 0,0 40x20 c15 fill", "line 0,0 39,0 c5", "circle 5,5 r3 c2 fill",
// "text 4,4 f0 c0 bg- \"3\"", "image 1,2 s7", "dotbox 1,2 3x4 c0", or "op 0xNN").
#pragma once

#include "ui_backend.h"

void fake_reset(void);                 // empty log and queue, clock offset 0, default theme
const char *fake_log(void);
void fake_clear(void);                 // empty the log
int fake_count(const char *text);      // lines of the log that contain text
int fake_batches(void);                // "batch" lines in the log
void fake_push(const wm_event *ev);    // the next uib_event_next returns it
void fake_set_theme(const uint8_t *colors, int n);
void fake_advance(long ms);            // uib_now_ms moves on
void fake_fail_next_event(int err);    // uib_event_next fails once with err
// The clipboard (uib_clip_*): kept here; fake_clip is its text ("" when
// empty, NUL-ended), fake_clip_fail makes the next clipboard call fail.
void fake_clip_put(uint8_t type, const char *text);
const char *fake_clip(void);
void fake_clip_fail(int err);
// Card image slots (uib_image_*, uib_upload): slots count up from 0 after
// fake_reset; logged as "image alloc 0", "image free 0", "upload 0 40x20 409"
// (slot, the FVB's size, bytes). The next alloc or upload fails with err.
void fake_image_fail(int err);
void fake_upload_fail(int err);
// Card font slots (uib_font_*): 8-15, logged "font alloc 8", "font free 8"; the next alloc fails with err.
void fake_font_fail(int err);

// Card events for window win (client part).
void fake_press(int win, int button, int x, int y, bool pressed);
void fake_press_mods(int win, int button, int x, int y, bool pressed, unsigned mods);
void fake_press_double(int win, int button, int x, int y);   // a press that is the second of a double click
void fake_press_double_mods(int win, int button, int x, int y, unsigned mods);
void fake_move(int win, int x, int y, unsigned buttons);
void fake_move_mods(int win, int x, int y, unsigned buttons, unsigned mods);
void fake_key(int win, int hid, uint32_t ch, unsigned mods, bool pressed);
void fake_expose(int win, int x, int y, int w, int h);
void fake_wm(int type, int win);
void fake_geometry(int win, int x, int y, int w, int h);   // WM_EV_GEOMETRY
void fake_set_screen(int w, int h);    // the screen's size (default 640x480)       // a WM event without fields (CLOSE_REQUESTED, LOST...)
