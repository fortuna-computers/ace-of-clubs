// Screenshots' rules (task 12.3b), apart from the WM's I/O: which
// rectangle to ask the card for, one shot at a time, and how a shot ends.
// The card sends the picture as an FVB file, chunk by chunk, each chunk
// asked for with fc_screenshot_next; wm_clients.c sends the asks and
// forwards the chunks as SHOT_DATA. Plain C, host-tested
// (test/test_wm_shot.c).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_proto.h"

#define WM_SHOT_CARD_PROTOCOL 4  // the card's first protocol version with screenshots
#define WM_SHOT_WAIT_MS 2000     // a chunk not back in this time: the shot fails (EIO)
// SHOT_DATA messages one card chunk takes.
#define WM_SHOT_PIECES ((FC_SCREENSHOT_CHUNK_MAX + WM_SHOT_DATA_MAX - 1) / WM_SHOT_DATA_MAX)

typedef struct {
    bool active;
    bool asked;                  // a next is out to the card, its chunk not back yet
    uint32_t client;             // the asking client's serial (it may go meanwhile)
    uint16_t req;
    uint32_t bytes;              // FVB bytes received so far
    long asked_at;               // ms of the last next
} wm_shot_state;

// SHOT: starts s for client's req and sets *r to the card's rectangle (all
// 0: the whole screen). focused: the focused window's frame rectangle, NULL
// for none. Returns 0, or an errno with s unchanged: EBUSY (a shot runs),
// ENOTSUP (card_protocol below 4), EINVAL (an unknown what), ENOENT (what
// is WM_SHOT_WINDOW and no window has the focus), EIO (none of it is on
// screen).
int wm_shot_begin(wm_shot_state *s, uint8_t what, uint8_t card_protocol, const wm_rect *focused,
                  uint32_t client, uint16_t req, wm_rect *r);

// A next went to the card at now (ms).
void wm_shot_asked(wm_shot_state *s, long now);

// A chunk came from the card. false: no shot waits for one (a late chunk
// after a timeout): drop it. Otherwise *status is -1 while more is due, or
// the shot's end (s then inactive): 0, or EIO for an empty last chunk with
// no data before it (no picture).
bool wm_shot_chunk(wm_shot_state *s, const FcScreenshotChunk *c, int *status);

// The chunk asked for at asked_at is overdue at now: the shot ends (EIO).
bool wm_shot_overdue(wm_shot_state *s, long now);
