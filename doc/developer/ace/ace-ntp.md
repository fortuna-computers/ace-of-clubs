# ace/ntp.h

The clock set from the network. While Wi-Fi is connected the kernel asks an NTP server for the time when the link gets an address, then every `ntp.interval` seconds, and sets the system clock and the clock chip. Both hold UTC, so the server's answer is stored as it is; `clock.utc_offset` only sets the zone `localtime` shows. The clock is stepped, never slewed: it may move backwards.

Settings ([Configuration](../../user/configuration.md)): `clock.utc_offset` (not set: UTC; NTP works either way), `ntp.enabled`, `ntp.server`, `ntp.interval`. See also the [`ntp`](../../user/apps/shell/ntp.md) command. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does. `ENODEV` means networking did not start at boot.

## Functions

- [`ace_ntp_sync`](#ace_ntp_sync)
- [`ace_ntp_status`](#ace_ntp_status)

## ace_ntp_sync

### Synopsis

```c fragment
int ace_ntp_sync(void);
```

Lua: `ace.ntp_sync()`

### Description

Reads the settings again and asks the server now. It returns at once and succeeds even when nothing can happen (off, no Wi-Fi): the status says why.

### Return value

0, or -1. Poll `ace_ntp_status` for the state to become `ACE_NTP_SYNCED`.

## ace_ntp_status

### Synopsis

```c fragment
typedef enum {
    ACE_NTP_OFF,         // ntp.enabled = no
    ACE_NTP_NO_OFFSET,   // never reported now (unset means UTC); kept so the numbers do not move
    ACE_NTP_WAITING,     // no answer yet since boot or since ace_ntp_sync
    ACE_NTP_SYNCED,      // an answer was applied since then
} ace_ntp_state_t;

typedef struct {
    ace_ntp_state_t state;
    char server[ACE_NTP_SERVER_MAX + 1];
    int utc_offset;          // minutes east of UTC; 0 when not set
    unsigned interval;       // seconds
    long long last_sync;     // UTC (seconds since 1970); 0 = never
    long long last_step_ms;  // server's time minus the clock, before the last step
    char last_error[128];    // "" or what went wrong
} ace_ntp_status_t;

int ace_ntp_status(ace_ntp_status_t *st);
```

Lua: `ace.ntp_status()`

### Description

Gives the current state.

### Parameters

- `st`: filled in

### Return value

0, or -1 with `EINVAL` when `st` is `NULL`. In Lua: a table `{ state, server, utc_offset, interval, last_sync, last_step_ms, last_error }`, with `state` one of `"off"`, `"no_offset"`, `"waiting"`, `"synced"`.
