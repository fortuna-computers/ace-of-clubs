# ace/wifi.h

Wi-Fi in station mode (the board joins a network). See also [Wi-Fi and network](../../user/network.md) and the [`wifi`](../../user/apps/shell/wifi.md) command. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

The board remembers one network (in flash) and connects to it at boot. Connecting never blocks: `ace_wifi_connect` starts it, and `ace_wifi_status` shows how it goes (`CONNECTING`, then `CONNECTED` or a `last_error`). A dropped link or a failed try is retried after 1, 2, 4... up to 60 s, forever, except after a wrong password, which waits for `ace_wifi_connect` or `ace_wifi_on`. The calls are machine-wide: any program may change the connection.

Settings (read at boot): `wifi.enabled` (`no` keeps the radio off across boots; `ace_wifi_on` and `ace_wifi_off` write it) and `wifi.hostname`.

Errors common to every call: `ENODEV` (Wi-Fi did not start at boot). Calls that save `wifi.enabled` (connect, on, off) switch the radio even when the setting cannot be saved, then fail with `ENOENT` (no SD card: the change will not last a reboot) or `EIO`.

## Functions

- [`ace_wifi_connect`](#ace_wifi_connect)
- [`ace_wifi_on`](#ace_wifi_on)
- [`ace_wifi_off`](#ace_wifi_off)
- [`ace_wifi_forget`](#ace_wifi_forget)
- [`ace_wifi_scan`](#ace_wifi_scan)
- [`ace_wifi_status`](#ace_wifi_status)

## ace_wifi_connect

### Synopsis

```c fragment
#define ACE_WIFI_SSID_MAX     32
#define ACE_WIFI_PASSWORD_MIN 8    // "" is an open network
#define ACE_WIFI_PASSWORD_MAX 63

int ace_wifi_connect(const char *ssid, const char *password);
```

Lua: `ace.wifi_connect(ssid [, password])`

### Description

Saves `ssid` and `password` (`NULL` or "" for an open network) as the network to use, turns Wi-Fi on and starts connecting. Returns at once.

### Return value

0, or -1 with `EINVAL` (`ssid` NULL, "" or too long, or a password outside 8 to 63 bytes).

## ace_wifi_on

### Synopsis

```c fragment
int ace_wifi_on(void);
```

Lua: `ace.wifi_on()`

### Description

Turns the radio on and connects to the saved network, if there is one; also tries again after a wrong password. Stays on across boots.

## ace_wifi_off

### Synopsis

```c fragment
int ace_wifi_off(void);
```

Lua: `ace.wifi_off()`

### Description

Turns the radio off; stays off across boots.

## ace_wifi_forget

### Synopsis

```c fragment
int ace_wifi_forget(void);
```

Lua: `ace.wifi_forget()`

### Description

Erases the saved network and drops the link; the radio stays on or off.

## ace_wifi_scan

### Synopsis

```c fragment
#define ACE_WIFI_SCAN_MAX 32   // networks kept from one scan

typedef struct {
    char ssid[ACE_WIFI_SSID_MAX + 1];  // "" for a hidden network
    int rssi;                          // dBm
    int channel;
    bool secured;                      // needs a password
} ace_wifi_ap_t;

int ace_wifi_scan(ace_wifi_ap_t *aps, size_t max);
```

Lua: `ace.wifi_scan()`

### Description

Looks for networks (blocks about 2 seconds) and copies up to `max` of them into `aps`, strongest first.

### Return value

How many were found, which may be more than `max`; or -1 with `ENETDOWN` (Wi-Fi is off), `EBUSY` (another scan, or a connect in progress: try again), `ETIMEDOUT` or `EINTR`. In Lua: a list of `{ ssid, rssi, channel, secured }`.

## ace_wifi_status

### Synopsis

```c fragment
typedef enum {
    ACE_WIFI_OFF,         // radio off
    ACE_WIFI_IDLE,        // radio on, not trying: no network saved, or gave up
    ACE_WIFI_CONNECTING,  // trying, or waiting to try again
    ACE_WIFI_CONNECTED,   // has an IP address
} ace_wifi_state_t;

typedef struct {
    ace_wifi_state_t state;
    char ssid[ACE_WIFI_SSID_MAX + 1];   // the saved network; "" when none
    int rssi;                           // dBm; 0 unless connected
    int channel;                        // 0 unless connected
    uint8_t mac[6];                     // the board's own
    uint32_t ip, netmask, gateway, dns; // network byte order; 0 unless connected
    char last_error[32];                // e.g. "wrong password"; "" after success
} ace_wifi_status_t;

int ace_wifi_status(ace_wifi_status_t *st);
```

Lua: `ace.wifi_status()`

### Description

Gives the current state.

### Parameters

- `st`: filled in

### Return value

0, or -1 with `EINVAL` when `st` is `NULL`. In Lua: `{ state, ssid, mac, last_error }` and, when connected, `rssi`, `channel`, `ip`, `netmask`, `gateway`, `dns` (addresses as `"a.b.c.d"`); `state` is `"off"`, `"idle"`, `"connecting"` or `"connected"`.
