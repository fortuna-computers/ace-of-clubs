// Networking: Wi-Fi in station mode (task 8.1), on ESP-IDF's Wi-Fi driver
// and lwIP. Programs reach it through <ace/wifi.h> (proc_ace_wifi.c).
//
// One remembered network, kept by the Wi-Fi driver in its own NVS storage.
// Two settings in config (config.h), read at boot:
//   wifi.enabled   "no" keeps the radio off across boots (net_wifi_off)
//   wifi.hostname  the name DHCP announces (default "ace-of-clubs")
// Connecting never blocks the caller: net_wifi_connect starts it, and
// net_wifi_status shows how it goes. A dropped link or a failed try is
// retried after 1, 2, 4... up to 60 s, forever, except after a wrong
// password (until the next net_wifi_connect, net_wifi_on or boot).
// State changes are logged on the debug console (tag "net").
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define NET_SSID_MAX         32
#define NET_PASSWORD_MIN     8     // WPA/WPA2/WPA3 passphrase limits;
#define NET_PASSWORD_MAX     63    //   "" is an open network
#define NET_ERROR_MAX        31
#define NET_SCAN_MAX         32    // networks kept from one scan
#define NET_HOSTNAME_DEFAULT "ace-of-clubs"

typedef enum {
    NET_WIFI_OFF,          // radio stopped (wifi.enabled = no, or net_wifi_off)
    NET_WIFI_IDLE,         // radio on, not trying: no network saved, or gave up
    NET_WIFI_CONNECTING,   // trying, or waiting to retry
    NET_WIFI_CONNECTED,    // has an IP address
} net_wifi_state_t;

typedef struct {
    net_wifi_state_t state;
    char ssid[NET_SSID_MAX + 1];         // the saved network; "" when none
    int rssi;                            // dBm; 0 unless connected
    int channel;                         // 0 unless connected
    uint8_t mac[6];                      // the board's station MAC
    uint32_t ip, netmask, gateway, dns;  // network byte order; 0 unless connected
    char last_error[NET_ERROR_MAX + 1];  // why the last try failed; "" after success
} net_wifi_status_t;

typedef struct {
    char ssid[NET_SSID_MAX + 1];         // "" for a hidden network
    int rssi;                            // dBm
    int channel;
    bool secured;                        // needs a password
} net_wifi_ap_t;

// Errors common to the calls below: ESP_ERR_INVALID_STATE when net_init
// failed or wasn't called. Where a call saves wifi.enabled, a failed save
// returns config_set's error (ESP_ERR_NOT_FOUND: no card) after the radio
// has switched anyway.

// Start the stack at boot: NVS, the network interface, the Wi-Fi driver,
// and the radio unless wifi.enabled is "no"; connects to the saved network,
// if any, in the background. Call after the SD card is mounted, so the
// card's settings count. Returns at once.
esp_err_t net_init(void);

// Save ssid and password (NULL or "" for an open network) as the network
// to use, turn Wi-Fi on (wifi.enabled = yes) and start connecting.
// ESP_ERR_INVALID_ARG: ssid NULL, "" or over NET_SSID_MAX bytes, password
// not "" and outside NET_PASSWORD_MIN..MAX. ESP_ERR_NOT_FOUND: connecting,
// but wifi.enabled could not be saved (no card): it won't last a reboot.
esp_err_t net_wifi_connect(const char *ssid, const char *password);

// Turn the radio on and connect to the saved network, if any; also retries
// after a wrong password. Saves wifi.enabled = yes.
// ESP_ERR_NOT_FOUND: on, but the setting could not be saved (as above).
esp_err_t net_wifi_on(void);

// Turn the radio off, so it stays off across boots (wifi.enabled = no).
// ESP_ERR_NOT_FOUND: off, but the setting could not be saved.
esp_err_t net_wifi_off(void);

// Erase the saved network and drop the link; the radio stays as it is.
esp_err_t net_wifi_forget(void);

// Look for networks (about 2 s) and copy up to max of them into aps,
// strongest first; *count is how many were found (at most NET_SCAN_MAX are
// kept), which may be more than max. Holds no lock while it waits: every
// 100 ms it calls check (if not NULL), which may end the calling task, or
// return false to give up (ESP_ERR_TIMEOUT). ESP_ERR_WIFI_NOT_STARTED: Wi-Fi is off.
// ESP_ERR_WIFI_STATE: busy (another scan, or a connect in progress).
esp_err_t net_wifi_scan(net_wifi_ap_t *aps, int max, int *count, bool (*check)(void));

// A copy of the current state.
esp_err_t net_wifi_status(net_wifi_status_t *st);
