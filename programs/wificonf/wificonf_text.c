#include "wificonf_text.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

int wc_rows(const ace_wifi_ap_t *aps, int n, ace_wifi_ap_t *out, int max)
{
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (aps[i].ssid[0] == '\0')
            continue;
        int j = 0;
        while (j < count && strcmp(out[j].ssid, aps[i].ssid) != 0)
            j++;
        if (j < count) {
            if (aps[i].rssi > out[j].rssi)
                out[j] = aps[i];
        } else if (count < max) {
            out[count++] = aps[i];
        }
    }
    return count;
}

void wc_row_text(const ace_wifi_ap_t *ap, char *buf, size_t size)
{
    char name[WC_ROW_NAME_CELLS * 4 + 1];
    size_t len = 0;
    int cells = 0;
    for (const char *p = ap->ssid; *p != '\0' && cells < WC_ROW_NAME_CELLS; cells++) {
        do
            name[len++] = *p++;
        while (((unsigned char)*p & 0xC0) == 0x80);   // the rest of this character
    }
    for (; cells < WC_ROW_NAME_CELLS; cells++)
        name[len++] = ' ';
    name[len] = '\0';
    snprintf(buf, size, "%s %c %4d  ch%2d", name, ap->secured ? '*' : ' ', ap->rssi, ap->channel);
}

// Text into line, cut at a character boundary when it doesn't fit.
static void put(char line[WC_LINE_MAX], const char *fmt, const char *a, const char *b)
{
    int n = snprintf(line, WC_LINE_MAX, fmt, a, b);
    if (n >= WC_LINE_MAX) {
        n = WC_LINE_MAX - 1;
        while (n > 0 && ((unsigned char)line[n] & 0xC0) == 0x80)
            n--;
        line[n] = '\0';
    }
}

int wc_status_lines(const ace_wifi_status_t *st, char lines[WC_LINES][WC_LINE_MAX])
{
    int n = 0;
    switch (st->state) {
    case ACE_WIFI_CONNECTED:
        put(lines[n++], "Status: Connected to %s%s", st->ssid, "");
        break;
    case ACE_WIFI_CONNECTING:
        put(lines[n++], "Status: Connecting to %s%s", st->ssid, "...");
        break;
    case ACE_WIFI_OFF:
        put(lines[n++], "Status: Off%s%s", "", "");
        break;
    default:
        put(lines[n++], "Status: Idle%s%s", st->ssid[0] == '\0' ? ", no network saved" : "", "");
        break;
    }
    if (st->state == ACE_WIFI_CONNECTED) {
        const uint8_t *a = (const uint8_t *)&st->ip;   // network order: first byte first
        snprintf(lines[n++], WC_LINE_MAX, "IP %u.%u.%u.%u   Signal %d dBm", a[0], a[1], a[2], a[3],
                 st->rssi);
    }
    const uint8_t *m = st->mac;
    snprintf(lines[n++], WC_LINE_MAX, "MAC %02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3],
             m[4], m[5]);
    if (st->last_error[0] != '\0')
        put(lines[n++], "Error: %s%s", st->last_error, "");
    return n;
}

const char *wc_scan_error(int err)
{
    switch (err) {
    case ENETDOWN:
        return "Wi-Fi is off";
    case EBUSY:
        return "Busy connecting; press Scan again";
    case ETIMEDOUT:
        return "No answer from the radio";
    case ENODEV:
        return "No Wi-Fi on this board";
    }
    return strerror(err);
}

const char *wc_save_warning(int err)
{
    switch (err) {
    case ENOENT:
        return "but it won't last a reboot (no SD card)";
    case EIO:
        return "but the setting couldn't be saved";
    }
    return NULL;
}
