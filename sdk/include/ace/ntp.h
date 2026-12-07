// Ace of Clubs: NTP, the clock set from the network (task 8.3). Every call
// returns -1 and sets errno on failure.
//
// While Wi-Fi is connected the kernel asks an NTP server for the time when
// the link gets an address, then every ntp.interval seconds, and sets the
// system clock and the clock chip. Both hold local time (as everywhere in
// the system), so the server's UTC answer gets clock.utc_offset added. The
// clock is stepped, never slewed: it may move backwards.
//
// Settings (<ace/config.h>), read at boot and by ace_ntp_sync:
//   clock.utc_offset  "+HH:MM" or "-HH:MM" (-12:00..+14:00). Not set: NTP
//                     does nothing (it never assumes +00:00).
//   ntp.enabled       "no" turns NTP off (default yes)
//   ntp.server        one server name (default pool.ntp.org)
//   ntp.interval      seconds between syncs, 15 or more (default 3600)
//
// Errors common to every call: ENODEV, networking did not start at boot.
#pragma once

#define ACE_NTP_SERVER_MAX 63   // bytes

typedef enum {
    ACE_NTP_OFF,         // ntp.enabled = no
    ACE_NTP_NO_OFFSET,   // clock.utc_offset unset or invalid (last_error says which)
    ACE_NTP_WAITING,     // no answer yet since boot or since ace_ntp_sync
    ACE_NTP_SYNCED,      // an answer was applied since then
} ace_ntp_state_t;

typedef struct {
    ace_ntp_state_t state;
    char server[ACE_NTP_SERVER_MAX + 1];
    int utc_offset;              // minutes east of UTC; 0 when not set
    unsigned interval;           // seconds
    long long last_sync;         // local time (seconds since 1970); 0 = never
    long long last_step_ms;      // server's time minus the clock, before the last step
    char last_error[128];        // "" or what went wrong
} ace_ntp_status_t;

// Read the settings again and ask the server now; returns at once. It
// succeeds even when nothing can happen (off, no offset, no Wi-Fi): the
// status says why. Poll ace_ntp_status for the state to become SYNCED.
int ace_ntp_sync(void);

// The current state into *st. EINVAL: st is NULL.
int ace_ntp_status(ace_ntp_status_t *st);
