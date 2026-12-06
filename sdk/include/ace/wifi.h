// Ace of Clubs: Wi-Fi in station mode (the board joins a network). Every
// call returns -1 and sets errno on failure.
//
// The board remembers one network (in flash) and connects to it at boot.
// Connecting never blocks: ace_wifi_connect starts it, and ace_wifi_status
// shows how it goes (CONNECTING, then CONNECTED or a last_error). A dropped
// link or a failed try is retried after 1, 2, 4... up to 60 s, forever,
// except after a wrong password, which waits for ace_wifi_connect or
// ace_wifi_on. Machine-wide: any program may change it.
//
// Settings (<ace/config.h>, read at boot): wifi.enabled ("no" keeps the
// radio off across boots; ace_wifi_on/off write it) and wifi.hostname (the
// name given to the router, default "ace-of-clubs").
//
// Errors common to every call: ENODEV, Wi-Fi did not start at boot. Calls
// that save wifi.enabled (connect, on, off) switch the radio even when the
// setting can't be saved, then fail with ENOENT (no SD card: the change
// won't last a reboot) or EIO.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACE_WIFI_SSID_MAX     32   // bytes
#define ACE_WIFI_PASSWORD_MIN 8    // WPA2/WPA3 passphrases; "" is an open network
#define ACE_WIFI_PASSWORD_MAX 63
#define ACE_WIFI_SCAN_MAX     32   // networks kept from one scan

typedef enum {
    ACE_WIFI_OFF,          // radio off
    ACE_WIFI_IDLE,         // radio on, not trying: no network saved, or gave up
    ACE_WIFI_CONNECTING,   // trying, or waiting to try again
    ACE_WIFI_CONNECTED,    // has an IP address
} ace_wifi_state_t;

typedef struct {
    ace_wifi_state_t state;
    char ssid[ACE_WIFI_SSID_MAX + 1];    // the saved network; "" when none
    int rssi;                            // signal, dBm; 0 unless connected
    int channel;                         // 0 unless connected
    uint8_t mac[6];                      // the board's own
    uint32_t ip, netmask, gateway, dns;  // network byte order (as struct
                                         //   in_addr); 0 unless connected
    char last_error[32];                 // why the last try failed, e.g.
                                         //   "wrong password"; "" after success
} ace_wifi_status_t;

typedef struct {
    char ssid[ACE_WIFI_SSID_MAX + 1];    // "" for a hidden network
    int rssi;                            // dBm
    int channel;
    bool secured;                        // needs a password
} ace_wifi_ap_t;

// Save ssid and password (NULL or "" for an open network) as the network to
// use, turn Wi-Fi on and start connecting; returns at once.
// EINVAL: ssid NULL, "" or over ACE_WIFI_SSID_MAX bytes; a password outside
// ACE_WIFI_PASSWORD_MIN..MAX.
int ace_wifi_connect(const char *ssid, const char *password);

// Turn the radio on and connect to the saved network, if there is one;
// also tries again after a wrong password. Stays on across boots.
int ace_wifi_on(void);

// Turn the radio off; stays off across boots.
int ace_wifi_off(void);

// Erase the saved network and drop the link; the radio stays on or off.
int ace_wifi_forget(void);

// Look for networks (blocks about 2 s) and copy up to max of them into aps,
// strongest first. Returns how many were found, which may be more than max.
// ENETDOWN: Wi-Fi is off. EBUSY: another scan, or a connect in progress
// (try again). ETIMEDOUT: no answer from the radio. EINTR: interrupted.
int ace_wifi_scan(ace_wifi_ap_t *aps, size_t max);

// The current state into *st. EINVAL: st is NULL.
int ace_wifi_status(ace_wifi_status_t *st);
