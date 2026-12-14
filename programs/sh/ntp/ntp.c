// ntp: the terminal front end for NTP (task 8.3; <ace/ntp.h>).
//
//   ntp          state, server, offset, last sync
//   ntp sync     ask the server now and wait (up to 10 s) for the answer
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ace/ntp.h>
#include <ace/wifi.h>

#define WAIT_MS 10000
#define STEP_MS 200

static int usage(void)
{
    fprintf(stderr, "usage: ntp [sync]\n");
    return 2;
}

static const char *state_name(ace_ntp_state_t state)
{
    static const char *const names[] = { "off", "no offset", "waiting", "synced" };
    return (unsigned)state < 4 ? names[state] : "?";
}

static void print_offset(const ace_ntp_status_t *st)
{
    if (st->state == ACE_NTP_NO_OFFSET) {
        printf("utc offset: not set\n");
        return;
    }
    int m = st->utc_offset < 0 ? -st->utc_offset : st->utc_offset;
    printf("utc offset: %c%02d:%02d\n", st->utc_offset < 0 ? '-' : '+', m / 60, m % 60);
}

// "last sync: 2026-12-06 19:20:01 (clock moved +4.213 s)" or "never".
static void print_last_sync(const ace_ntp_status_t *st)
{
    if (st->last_sync == 0) {
        printf("last sync:  never\n");
        return;
    }
    time_t t = (time_t)st->last_sync;
    struct tm tm;
    char when[24] = "?";
    if (gmtime_r(&t, &tm) != NULL)   // the clock is local time, TZ unset
        strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    long long ms = st->last_step_ms;
    printf("last sync:  %s (clock moved %c%lld.%03lld s)\n", when, ms < 0 ? '-' : '+',
           (ms < 0 ? -ms : ms) / 1000, (ms < 0 ? -ms : ms) % 1000);
}

static int get_status(ace_ntp_status_t *st)
{
    if (ace_ntp_status(st) != 0) {
        fprintf(stderr, "ntp: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

static int cmd_status(void)
{
    ace_ntp_status_t st;
    if (get_status(&st) != 0)
        return 1;
    printf("state:      %s\n", state_name(st.state));
    printf("server:     %s\n", st.server);
    print_offset(&st);
    printf("interval:   %u s\n", st.interval);
    print_last_sync(&st);
    if (st.last_error[0] != '\0')
        printf("last error: %s\n", st.last_error);
    if (st.state == ACE_NTP_NO_OFFSET)
        printf("set it with: config set clock.utc_offset -03:00\n");
    return 0;
}

static int cmd_sync(void)
{
    // Asking first rereads the settings, so a state that needs no network
    // (off, no offset) is reported whether or not Wi-Fi is up.
    if (ace_ntp_sync() != 0) {
        fprintf(stderr, "ntp: sync: %s\n", strerror(errno));
        return 1;
    }
    ace_ntp_status_t st;
    if (get_status(&st) != 0)
        return 1;
    if (st.state == ACE_NTP_OFF) {
        fprintf(stderr, "ntp: off (ntp.enabled is no)\n");
        return 1;
    }
    if (st.state == ACE_NTP_NO_OFFSET) {
        fprintf(stderr, "ntp: %s\n", st.last_error);
        return 1;
    }
    ace_wifi_status_t wifi;
    if (ace_wifi_status(&wifi) != 0 || wifi.state != ACE_WIFI_CONNECTED) {
        fprintf(stderr, "ntp: Wi-Fi is not connected\n");
        return 1;
    }
    for (int waited = 0;; waited += STEP_MS) {
        if (get_status(&st) != 0)
            return 1;
        if (st.state == ACE_NTP_SYNCED) {
            print_last_sync(&st);
            if (st.last_error[0] != '\0')
                fprintf(stderr, "ntp: %s\n", st.last_error);
            return 0;
        }
        if (waited >= WAIT_MS) {
            fprintf(stderr, "ntp: no answer from %s\n", st.server);
            return 1;
        }
        usleep(STEP_MS * 1000);
    }
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return cmd_status();
    if (argc == 2 && strcmp(argv[1], "sync") == 0)
        return cmd_sync();
    return usage();
}
