// A fake backend for the game library's host tests (game_backend.h): it
// keeps every draw batch's bytes, hands out slots, records uploads, queues
// events for gb_event_next, and keeps a clock that waiting moves on.
#pragma once

#include "game_backend.h"

void fake_reset(void);                      // nothing drawn, queued or uploaded; clock 0
const uint8_t *fake_drawn(size_t *n);       // every batch's bytes, in order
int fake_batches(void);                     // draw batches so far
void fake_push(const wm_event *ev);         // the next gb_event_next returns it
void fake_advance(int64_t us);              // the clock moves on
int fake_uploads(int slot);                 // uploads into slot so far
int fake_slots_live(void);                  // slots allocated and not freed
void fake_fail_events(int err);             // gb_event_next fails from now on with err
void fake_fail_lend(int err);                // gb_lend fails from now on with err
bool fake_lent(void);                       // the card is lent now
int fake_opens(void);                       // window opens and closes so far
int fake_closes(void);
void fake_fail_open(int err);                // the window open fails with err (ENOENT: no WM)
