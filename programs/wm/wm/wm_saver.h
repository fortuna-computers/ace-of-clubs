// The screen saver's rules (task 9.29b), apart from the WM's I/O: after
// idle_ms with no keyboard or mouse input the WM starts /sys/scrsavers/<name>
// (or /sd/scrsavers/<name>) once, and it ends on its own at the first input.
// wm.c does the I/O. Plain C, host-tested (test/test_wm_saver.c).
#pragma once

#include <stdbool.h>

#define WM_SAVER_NAME_MAX 32
#define WM_SAVER_MINUTES_DEFAULT 10

typedef struct {
    char name[WM_SAVER_NAME_MAX];  // wm.screensaver; "" or "none" = off
    long idle_ms;                  // wm.screensaver_minutes * 60000; 0 = off
    long last_input;               // ms
    int pid;                       // the running saver, -1 when none
    bool tried;                    // a start failed during this idle stretch
} wm_saver_state;

// Set the keys: name (NULL or "" = off) and minutes text (NULL or "" = the
// default 10; "0" = off; anything else not a number is the default and sets
// *bad). Restarts the idle count at now; keeps a running pid.
void wm_saver_configure(wm_saver_state *s, const char *name, const char *minutes, long now,
                        bool *bad);

// Whether the name is a plain file name: letters, digits, '.', '_', '-'; not
// empty, "." or "..".
bool wm_saver_name_ok(const char *name);

// A key or mouse event, or the end of a retake: restarts the count.
void wm_saver_input(wm_saver_state *s, long now);

// Whether to start the saver now.
bool wm_saver_due(const wm_saver_state *s, long now, bool card_lent);

// Ms until it is due (0 when due), -1 when never (off, running or tried).
int wm_saver_timeout(const wm_saver_state *s, long now);

// The start's result: pid < 0 is a failure (not tried again until input).
void wm_saver_started(wm_saver_state *s, int pid);

// A launched program ended; true when it was the saver.
bool wm_saver_ended(wm_saver_state *s, int pid, long now);
