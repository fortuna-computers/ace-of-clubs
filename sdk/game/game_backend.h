// The game library's only contact with the outside (tasks 9.17a, 9.17e): the
// window or the card, draw bytes, image slots, events and the clock. Two
// backends implement the table below: gb_window (game_backend_wm.c, a window
// over <wm_client.h>; the host tests link a fake, test/fake_backend.c) and
// gb_card (game_backend_card.c, full screen over the gpu fd). game_open picks
// one with gb_select; the gb_* calls go to it. Calls return -1 and errno on
// failure; a WM that is gone is EPIPE.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_client.h"

typedef struct {
    int (*open)(const char *title, int w, int h);   // connect and create the window / the card
    void (*close)(void);                            // give it back
    int (*draw)(const uint8_t *bytes, size_t n);    // one batch, up to WM_BATCH_MAX
    int (*frame_end)(void);                         // the frame is complete: swap it (NULL: nothing to do)
    int (*image_alloc)(void);                       // a card slot, or -1 (ENOSPC)
    int (*image_free)(int slot);
    int (*upload)(int slot, const void *fvb, size_t n);
    // The next event: 1, 0 (none in timeout_ms; -1 waits forever), or -1.
    int (*event_next)(wm_event *ev, int timeout_ms);
    // Frames are paced on the card's "frame shown" events (delivered as
    // WM_EV_CARD / FC_EV_FRAME_SHOWN): the loop sends one at a time.
    bool paced;
} gbackend;

extern const gbackend gb_window;
extern const gbackend gb_card;

// The card's mouse pointer while the card backend has the card (game_pointer):
// remembered (hidden by default), applied at every open, shown again at close. 0, or -1/errno.
int gb_card_pointer(bool show);

// The WM lends the card for full screen (task 9.17d), for the window backend:
// on with wait_focus waits for a new window's focus first (game_open; a
// running game already has it, or gets EPERM). 0, or -1 and errno
// (wm_fullscreen's).
int gb_lend(bool on, bool wait_focus);

void gb_select(const gbackend *b);              // the backend the calls below go to
bool gb_paced(void);

int gb_open(const char *title, int w, int h);
void gb_close(void);
int gb_draw(const uint8_t *bytes, size_t n);
int gb_frame_end(void);
int gb_image_alloc(void);
int gb_image_free(int slot);
int gb_upload(int slot, const void *fvb, size_t n);
int gb_event_next(wm_event *ev, int timeout_ms);
int64_t gb_now_us(void);                        // CLOCK_MONOTONIC
