// The game library's only contact with the outside (task 9.17a): the
// window, draw bytes, image slots, events and the clock. game_backend_wm.c
// is the real one (a window over <wm_client.h>); the host tests link a fake
// (test/fake_backend.c). Calls return -1 and errno on failure; a WM that is
// gone is EPIPE.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wm_client.h"

int gb_open(const char *title, int w, int h);   // connect and create the window
void gb_close(void);                            // destroy it and disconnect
int gb_draw(const uint8_t *bytes, size_t n);    // one batch for the window, up to WM_BATCH_MAX
int gb_image_alloc(void);                       // a card slot, or -1 (ENOSPC)
int gb_image_free(int slot);
int gb_upload(int slot, const void *fvb, size_t n);
// The next event: 1, 0 (none in timeout_ms; -1 waits forever), or -1.
int gb_event_next(wm_event *ev, int timeout_ms);
int64_t gb_now_us(void);                        // CLOCK_MONOTONIC
