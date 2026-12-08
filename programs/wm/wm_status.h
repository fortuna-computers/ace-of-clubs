// The bar's right side (task 9.1.2): the clock's text and when to redraw
// it, and the Wi-Fi drop-down's lines. Plain C, host-tested
// (test/test_wm_start.c); wm_menubar.c draws them.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <ace/wifi.h>

#include "wm_menu.h"

#define WM_CLOCK_FORMAT "%H:%M"        // [wm] clock_format's default
#define WM_CLOCK_UNSET "--:--"
#define WM_WIFI_LINES 5
#define WM_WIFI_LINE_MAX 41         // a menu label (40 bytes) and its NUL
#define WM_WIFI_CONFIGURE 1         // the Wi-Fi drop-down's "Configure..." item id
#define WM_WIFI_ITEMS (WM_WIFI_LINES + 3)   // title, lines, separator, Configure...

// Whether the clock has been set: from 2026-01-01 on (provisional).
bool wm_clock_is_set(time_t t);

// The bar's clock: strftime(format) of tm (t's local time), WM_CLOCK_UNSET
// while the clock isn't set; an empty format is WM_CLOCK_FORMAT.
void wm_clock_text(time_t t, const struct tm *tm, const char *format, char *buf, size_t size);

// ms until the clock's text may change, at t plus ms (0-999) into its
// second: the next minute, or the next second when format shows seconds.
long wm_clock_next_ms(time_t t, long ms, const char *format);

// The Wi-Fi drop-down: the network's name ("No network saved"), the state
// (Connected, Connecting..., Off, Idle), and when connected the IP address
// and signal; then last_error when set. Returns how many lines.
int wm_wifi_lines(const ace_wifi_status_t *st, char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX]);

// The whole Wi-Fi drop-down: the title "Wi-Fi", wm_wifi_lines (disabled; their
// text is kept in lines), a separator and "Configure...". Returns the item
// count (0 when max is under WM_WIFI_ITEMS).
int wm_wifi_items(const ace_wifi_status_t *st, char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX],
                  wm_menu_item *items, int max);

// An IPv4 address in network byte order as "192.168.1.2".
void wm_ip_text(uint32_t ip, char *buf, size_t size);

// About's uptime: "Up 42 s", "Up 3 min", "Up 2 h 05 min", "Up 3 d 4 h".
void wm_uptime_text(long seconds, char *buf, size_t size);
