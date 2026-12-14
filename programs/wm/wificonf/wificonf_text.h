// The Wi-Fi config app's texts (task 9.4a): plain C with no ui calls, so
// they are host-tested (programs/wm/wificonf/test/test_wificonf.c).
#pragma once

#include <stddef.h>

#include <ace/wifi.h>

#define WC_ROW_NAME_CELLS 20      // an SSID's width in a list row (provisional)
#define WC_ROW_MAX 128            // a row's text, with its NUL
#define WC_LINES 4                // status, IP and signal, MAC, error
#define WC_LINE_MAX 48

// The scan's networks as list rows: hidden ones (empty SSID) left out, the
// same SSID seen from several access points merged (the strongest kept, in
// the place of the first), the order kept. Returns how many fit in out (max).
int wc_rows(const ace_wifi_ap_t *aps, int n, ace_wifi_ap_t *out, int max);

// "HomeNet              * -52  ch 6": the SSID cut or padded to
// WC_ROW_NAME_CELLS characters, "*" when secured, signal, channel.
void wc_row_text(const ace_wifi_ap_t *ap, char *buf, size_t size);

// The status as lines: "Status: ...", when connected "IP a.b.c.d   Signal
// -52 dBm", "MAC xx:xx:xx:xx:xx:xx", and "Error: ..." when last_error is set.
// Returns how many (at most WC_LINES).
int wc_status_lines(const ace_wifi_status_t *st, char lines[WC_LINES][WC_LINE_MAX]);

// The list's single row for a failed scan (errno err); never NULL.
const char *wc_scan_error(int err);

// What to tell when connect/on/off failed with err but did switch the radio:
// "but it won't last a reboot (no SD card)"; NULL for any other error.
const char *wc_save_warning(int err);
