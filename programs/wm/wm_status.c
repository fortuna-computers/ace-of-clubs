// The clock's text and the Wi-Fi drop-down's lines (wm_status.h).
#include "wm_status.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CLOCK_SET_FROM 1767225600      // 2026-01-01 00:00:00 UTC

bool wm_clock_is_set(time_t t)
{
    return t >= CLOCK_SET_FROM;
}

void wm_clock_text(time_t t, const struct tm *tm, const char *format, char *buf, size_t size)
{
    if (format == NULL || format[0] == '\0')
        format = WM_CLOCK_FORMAT;
    if (!wm_clock_is_set(t) || strftime(buf, size, format, tm) == 0)
        snprintf(buf, size, "%s", WM_CLOCK_UNSET);
}

// Whether format shows seconds (%S, %T, %r, %s, %c).
static bool shows_seconds(const char *format)
{
    for (const char *p = format; p != NULL && (p = strchr(p, '%')) != NULL; p += 2) {
        if (p[1] == '\0')
            break;
        if (strchr("STrsc", p[1]) != NULL)
            return true;
    }
    return false;
}

long wm_clock_next_ms(time_t t, long ms, const char *format)
{
    if (shows_seconds(format))
        return 1000 - ms;
    return (60 - (long)(t % 60)) * 1000 - ms;
}

static const char *state_name(ace_wifi_state_t s)
{
    switch (s) {
    case ACE_WIFI_OFF:        return "Off";
    case ACE_WIFI_IDLE:       return "Idle";
    case ACE_WIFI_CONNECTING: return "Connecting...";
    case ACE_WIFI_CONNECTED:  return "Connected";
    }
    return "?";
}

int wm_wifi_lines(const ace_wifi_status_t *st, char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX])
{
    int n = 0;
    snprintf(lines[n++], WM_WIFI_LINE_MAX, "%s", st->ssid[0] != '\0' ? st->ssid : "No network saved");
    snprintf(lines[n++], WM_WIFI_LINE_MAX, "%s", state_name(st->state));
    if (st->state == ACE_WIFI_CONNECTED) {
        char ip[16];
        wm_ip_text(st->ip, ip, sizeof ip);
        snprintf(lines[n++], WM_WIFI_LINE_MAX, "IP %s", ip);
        snprintf(lines[n++], WM_WIFI_LINE_MAX, "Signal %d dBm", st->rssi);
    }
    if (st->last_error[0] != '\0')
        snprintf(lines[n++], WM_WIFI_LINE_MAX, "%s", st->last_error);
    return n;
}

int wm_wifi_items(const ace_wifi_status_t *st, char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX],
                  wm_menu_item *items, int max)
{
    if (max < WM_WIFI_ITEMS)
        return 0;
    int n = 0, lines_n = wm_wifi_lines(st, lines);
    items[n++] = (wm_menu_item){ .depth = 0, .label = "Wi-Fi" };
    for (int i = 0; i < lines_n; i++)
        items[n++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_DISABLED, .label = lines[i] };
    items[n++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_SEPARATOR };
    items[n++] = (wm_menu_item){ .depth = 1, .id = WM_WIFI_CONFIGURE, .label = "Configure..." };
    return n;
}

void wm_ip_text(uint32_t ip, char *buf, size_t size)
{
    const uint8_t *a = (const uint8_t *)&ip;   // network order: first byte first
    snprintf(buf, size, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
}

void wm_uptime_text(long s, char *buf, size_t size)
{
    if (s < 60)
        snprintf(buf, size, "Up %ld s", s);
    else if (s < 3600)
        snprintf(buf, size, "Up %ld min", s / 60);
    else if (s < 86400)
        snprintf(buf, size, "Up %ld h %02ld min", s / 3600, s / 60 % 60);
    else
        snprintf(buf, size, "Up %ld d %ld h", s / 86400, s / 3600 % 24);
}
