// Lending the graphics card to one client (task 9.17d): the rules, apart
// from the WM's I/O. A client asks with WM_FULLSCREEN on for its focused
// window; the WM gives up its events fd (keeping a plain one, so the card
// never drops to terminal mode) and stops drawing. Off, or the client
// gone, starts the retake: the WM opens its events fd again, retrying while
// the card is still busy. wm.c does the I/O. Plain C, host-tested
// (test/test_wm_lend.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define WM_LEND_RETRY_MS 50        // a busy retake tries again this soon...
#define WM_LEND_SLOW_MS 1000       // ...for this long, then once a second (logged once)

typedef enum {
    WM_LEND_NONE,                  // the WM has the card
    WM_LEND_LENT,                  // a client has it
    WM_LEND_RETAKING,              // given back; the WM's events fd isn't open yet
} wm_lend_kind;

typedef struct {
    wm_lend_kind kind;
    uint32_t client;               // LENT: the holder's serial
    long since;                    // RETAKING: when it was given back (ms)
    long next;                     // RETAKING: the next try (ms)
    bool slow;                     // RETAKING: past WM_LEND_SLOW_MS (logged)
} wm_lend_state;

// FULLSCREEN on from client (a serial) for a window: whether the window is
// the client's and has the focus, whether a screenshot runs. 0 (s is LENT
// to client), or an errno with s unchanged: EBUSY (the card is lent or not
// back yet, to anyone, or a shot runs), EPERM (not the client's window, or
// not focused).
int wm_lend_ask(wm_lend_state *s, uint32_t client, bool win_owned, bool win_focused,
                bool shot_running);

// FULLSCREEN off, or the client gone: 0 (s is RETAKING, its first try due
// at now), or EINVAL when client doesn't hold the card.
int wm_lend_give_back(wm_lend_state *s, uint32_t client, long now);

// Whether a retake try is due at now.
bool wm_lend_retake_due(const wm_lend_state *s, long now);

// Ms until the next retake try (0 when due), -1 when none is pending.
int wm_lend_timeout(const wm_lend_state *s, long now);

// The try's result: ok (s is NONE) or busy (the next try in 50 ms, after
// 1 s of trying every 1 s). Returns true once, on the first busy try past
// 1 s: the WM logs it.
bool wm_lend_retake_result(wm_lend_state *s, bool ok, long now);
