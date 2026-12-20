// The widget library's only contact with the window manager (task 9.2.1):
// a narrow interface the library calls. ui_backend_wm.c is the real one
// (over <wm_client.h>); the host tests link a fake (test/fake_backend.c)
// that records draw batches and lets a test inject events.
// Calls return like <wm_client.h>'s: -1 and errno on failure.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_client.h"

int uib_connect(void);
void uib_disconnect(void);
int uib_fd(void);                       // -1: none to poll

// A window placed by the WM: its id, or -1. modal: a modal dialog (task
// 9.2.12a) over owner (a WM window id; 0: none).
int uib_window_create(const char *title, int w, int h, uint8_t background, bool fixed,
                      int owner, bool modal);
// A popup (no frame, above windows, never focused) with its client part at
// x, y on screen: its id, or -1.
int uib_popup_create(int x, int y, int w, int h, uint8_t background);
// The screen's size: 0, or -1.
int uib_screen(int *w, int *h);
int uib_window_destroy(int win);
int uib_window_title(int win, const char *title);
// Ask the WM to move or resize the client part (a GEOMETRY follows).
int uib_window_configure(int win, int x, int y, int w, int h);
int uib_menu_set(int win, const wm_menu_item *items, size_t n);
// A popup (context) menu at x, y in the window's client coordinates.
int uib_menu_popup(int win, int x, int y, const wm_menu_item *items, size_t n);
// One batch of card commands for the window's client part.
int uib_draw(int win, const uint8_t *bytes, size_t n);
// The theme's colors by role: how many, or -1.
int uib_theme_get(uint8_t *colors, int max);
// The next event without waiting: 1 (*ev filled), 0 (none), or -1.
int uib_event_next(wm_event *ev);
// The WM's clipboard (task 9.2.13), as wm_clip_set / wm_clip_get.
int uib_clip_set(uint8_t type, const void *data, size_t n);
void *uib_clip_get(uint8_t *type, size_t *n);
// Card image slots and FVB uploads (17.6c, the Markdown view's pictures), as
// wm_image_alloc, wm_image_free and wm_upload.
int uib_image_alloc(void);
int uib_image_free(int slot);
int uib_upload(int slot, const void *file, size_t n);
// Card font slots (18.5.2b, FVF uploads), as wm_font_alloc and wm_font_free (upload with uib_upload).
int uib_font_alloc(void);
int uib_font_free(int slot);
// A monotonic clock, in ms (timers).
long uib_now_ms(void);
