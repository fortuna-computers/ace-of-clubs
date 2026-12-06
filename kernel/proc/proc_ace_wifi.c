// The Ace of Clubs calls of <ace/wifi.h>: the net module's Wi-Fi calls
// (net.h) for programs, with ABI types of their own and errno.
#include <errno.h>
#include <stddef.h>
#include <string.h>

#include "esp_wifi.h"
#include "net.h"
#include "proc_own.h"
#include "proc_thread.h"
#include <ace/wifi.h>

_Static_assert(ACE_WIFI_SSID_MAX == NET_SSID_MAX && ACE_WIFI_PASSWORD_MIN == NET_PASSWORD_MIN
               && ACE_WIFI_PASSWORD_MAX == NET_PASSWORD_MAX && ACE_WIFI_SCAN_MAX == NET_SCAN_MAX,
               "ace/wifi.h limits");
_Static_assert((int)ACE_WIFI_OFF == NET_WIFI_OFF && (int)ACE_WIFI_IDLE == NET_WIFI_IDLE
               && (int)ACE_WIFI_CONNECTING == NET_WIFI_CONNECTING
               && (int)ACE_WIFI_CONNECTED == NET_WIFI_CONNECTED,
               "ace/wifi.h states");
_Static_assert(sizeof ((ace_wifi_status_t *)0)->last_error
               == sizeof ((net_wifi_status_t *)0)->last_error,
               "ace/wifi.h last_error");

// The scan writes straight into the program's array, so the two must match
// (if net_wifi_ap_t changes, copy field by field instead).
#define SAME_FIELD(f) (offsetof(ace_wifi_ap_t, f) == offsetof(net_wifi_ap_t, f) \
                       && sizeof ((ace_wifi_ap_t *)0)->f == sizeof ((net_wifi_ap_t *)0)->f)
_Static_assert(sizeof(ace_wifi_ap_t) == sizeof(net_wifi_ap_t) && SAME_FIELD(ssid)
               && SAME_FIELD(rssi) && SAME_FIELD(channel) && SAME_FIELD(secured),
               "ace_wifi_ap_t is net_wifi_ap_t");

static int fail(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_INVALID_STATE:    errno = ENODEV;    break;   // net_init failed
    case ESP_ERR_INVALID_ARG:      errno = EINVAL;    break;
    case ESP_ERR_NOT_FOUND:        errno = ENOENT;    break;   // setting not saved: no card
    case ESP_ERR_WIFI_NOT_STARTED: errno = ENETDOWN;  break;
    case ESP_ERR_WIFI_STATE:       errno = EBUSY;     break;
    case ESP_ERR_TIMEOUT:          errno = ETIMEDOUT; break;
    case ESP_ERR_NO_MEM:           errno = ENOMEM;    break;
    default:                       errno = EIO;       break;
    }
    return -1;
}

static int result(esp_err_t err)
{
    return err == ESP_OK ? 0 : fail(err);
}

int proc_ace_wifi_connect(const char *ssid, const char *password)
{
    return result(net_wifi_connect(ssid, password));
}

int proc_ace_wifi_on(void)
{
    return result(net_wifi_on());
}

int proc_ace_wifi_off(void)
{
    return result(net_wifi_off());
}

int proc_ace_wifi_forget(void)
{
    return result(net_wifi_forget());
}

int proc_ace_wifi_scan(ace_wifi_ap_t *aps, size_t max)
{
    if (max > 0 && aps == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (max > NET_SCAN_MAX)
        max = NET_SCAN_MAX;
    int count = 0;
    // proc_io_check ends the process on a kill; it returns false only when
    // the process is already ending, and then the scan gives up.
    esp_err_t err = net_wifi_scan((net_wifi_ap_t *)aps, (int)max, &count, proc_io_check);
    if (err == ESP_ERR_TIMEOUT && proc_stop_asked()) {
        errno = EINTR;
        return -1;
    }
    return err == ESP_OK ? count : fail(err);
}

int proc_ace_wifi_status(ace_wifi_status_t *st)
{
    if (st == NULL) {
        errno = EINVAL;
        return -1;
    }
    net_wifi_status_t ns;
    esp_err_t err = net_wifi_status(&ns);
    if (err != ESP_OK)
        return fail(err);
    memset(st, 0, sizeof *st);
    st->state = (ace_wifi_state_t)ns.state;
    memcpy(st->ssid, ns.ssid, sizeof st->ssid);
    st->rssi = ns.rssi;
    st->channel = ns.channel;
    memcpy(st->mac, ns.mac, sizeof st->mac);
    st->ip = ns.ip;
    st->netmask = ns.netmask;
    st->gateway = ns.gateway;
    st->dns = ns.dns;
    memcpy(st->last_error, ns.last_error, sizeof st->last_error);
    return 0;
}
