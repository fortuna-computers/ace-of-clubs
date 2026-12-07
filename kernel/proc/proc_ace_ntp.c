// The Ace of Clubs calls of <ace/ntp.h>: the net module's NTP calls (net.h)
// for programs, with ABI types of their own and errno.
#include <errno.h>
#include <string.h>

#include "net.h"
#include "proc_own.h"
#include <ace/ntp.h>

_Static_assert(ACE_NTP_SERVER_MAX == NET_NTP_SERVER_MAX, "ace/ntp.h limits");
_Static_assert(sizeof ((ace_ntp_status_t *)0)->last_error == NET_NTP_ERROR_MAX + 1,
               "ace/ntp.h last_error");
_Static_assert((int)ACE_NTP_OFF == NET_NTP_OFF && (int)ACE_NTP_NO_OFFSET == NET_NTP_NO_OFFSET
               && (int)ACE_NTP_WAITING == NET_NTP_WAITING && (int)ACE_NTP_SYNCED == NET_NTP_SYNCED,
               "ace/ntp.h states");

static int fail(esp_err_t err)
{
    errno = err == ESP_ERR_INVALID_STATE ? ENODEV : err == ESP_ERR_INVALID_ARG ? EINVAL : EIO;
    return -1;
}

int proc_ace_ntp_sync(void)
{
    esp_err_t err = net_ntp_sync();
    return err == ESP_OK ? 0 : fail(err);
}

int proc_ace_ntp_status(ace_ntp_status_t *st)
{
    if (st == NULL) {
        errno = EINVAL;
        return -1;
    }
    net_ntp_status_t ns;
    esp_err_t err = net_ntp_status(&ns);
    if (err != ESP_OK)
        return fail(err);
    memset(st, 0, sizeof *st);
    st->state = (ace_ntp_state_t)ns.state;
    memcpy(st->server, ns.server, sizeof st->server);
    st->utc_offset = ns.utc_offset_min;
    st->interval = ns.interval_s;
    st->last_sync = ns.last_sync;
    st->last_step_ms = ns.last_step_ms;
    memcpy(st->last_error, ns.last_error, sizeof st->last_error);
    return 0;
}
