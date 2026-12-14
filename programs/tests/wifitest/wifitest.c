// wifitest: checks <ace/wifi.h> (task 8.1) without needing a password:
// status, bad arguments, scan, and an off/on round trip with the
// wifi.enabled setting. Leaves Wi-Fi on or off as it found it. Prints one
// line per failed check and a summary.
// Trying a real network is the `wifi` command's job (programs/sh/wifi/).
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ace/config.h>
#include <ace/wifi.h>

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

static void sleep_ms(int ms)
{
    usleep((useconds_t)ms * 1000);
}

static bool terminated(const char *s, size_t size)
{
    return memchr(s, '\0', size) != NULL;
}

// --- checks

static void test_status(void)
{
    ace_wifi_status_t st;
    memset(&st, 0xAA, sizeof st);
    CHECK(ace_wifi_status(&st) == 0);
    CHECK((unsigned)st.state <= ACE_WIFI_CONNECTED);
    CHECK(terminated(st.ssid, sizeof st.ssid));
    CHECK(terminated(st.last_error, sizeof st.last_error));
    CHECK(st.mac[0] != 0xAA || st.mac[1] != 0xAA);   // filled in
    if (st.state != ACE_WIFI_CONNECTED)
        CHECK(st.ip == 0 && st.rssi == 0 && st.channel == 0);
    errno = 0;
    CHECK(ace_wifi_status(NULL) == -1 && errno == EINVAL);
}

static void test_bad_arguments(void)
{
    char long_ssid[ACE_WIFI_SSID_MAX + 2];
    memset(long_ssid, 'a', sizeof long_ssid - 1);
    long_ssid[sizeof long_ssid - 1] = '\0';
    char long_pass[ACE_WIFI_PASSWORD_MAX + 2];
    memset(long_pass, 'p', sizeof long_pass - 1);
    long_pass[sizeof long_pass - 1] = '\0';

    errno = 0;
    CHECK(ace_wifi_connect(NULL, "password") == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_wifi_connect("", "password") == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_wifi_connect(long_ssid, "password") == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_wifi_connect("net", "short") == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_wifi_connect("net", long_pass) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ace_wifi_scan(NULL, 4) == -1 && errno == EINVAL);
}

static ace_wifi_state_t state_now(void)
{
    ace_wifi_status_t st;
    return ace_wifi_status(&st) == 0 ? st.state : (ace_wifi_state_t)-1;
}

// A scan, tried again while the radio is busy connecting (EBUSY).
static int scan_retrying(ace_wifi_ap_t *aps, size_t max)
{
    for (int i = 0; i < 20; i++) {
        int n = ace_wifi_scan(aps, max);
        if (n >= 0 || errno != EBUSY)
            return n;
        sleep_ms(500);
    }
    return -1;
}

static void test_scan(void)
{
    ace_wifi_ap_t aps[ACE_WIFI_SCAN_MAX];
    memset(aps, 0xAA, sizeof aps);
    int n = scan_retrying(aps, ACE_WIFI_SCAN_MAX);
    CHECK(n >= 0);
    printf("wifitest: %d networks\n", n);
    for (int i = 0; i < n && i < ACE_WIFI_SCAN_MAX; i++) {
        CHECK(terminated(aps[i].ssid, sizeof aps[i].ssid));
        CHECK(aps[i].channel >= 1 && aps[i].channel <= 14);
        CHECK(aps[i].rssi < 10 && aps[i].rssi > -128);
        if (i > 0)
            CHECK(aps[i].rssi <= aps[i - 1].rssi);   // strongest first
    }
    // max 0: only the count
    int n0 = scan_retrying(NULL, 0);
    CHECK(n0 >= 0);
}

// "yes", "no" or "" (not readable).
static void enabled_setting(char out[8])
{
    if (ace_config_get("wifi", "enabled", "yes", out, 8) != 0)
        out[0] = '\0';
}

// off: state OFF, scan refused, setting "no" (when it can be saved); then
// on again: not OFF, setting "yes".
static void test_off_on(void)
{
    char setting[8];
    errno = 0;
    int r = ace_wifi_off();
    bool saved = r == 0;
    CHECK(r == 0 || errno == ENOENT);   // ENOENT: no card to save it on
    CHECK(state_now() == ACE_WIFI_OFF);
    if (saved) {
        enabled_setting(setting);
        CHECK(strcmp(setting, "no") == 0);
    }
    ace_wifi_ap_t ap;
    errno = 0;
    CHECK(ace_wifi_scan(&ap, 1) == -1 && errno == ENETDOWN);
    errno = 0;
    r = ace_wifi_off();   // twice: fine
    CHECK(r == 0 || errno == ENOENT);

    errno = 0;
    r = ace_wifi_on();
    CHECK(r == 0 || errno == ENOENT);
    CHECK(state_now() != ACE_WIFI_OFF);
    if (saved) {
        enabled_setting(setting);
        CHECK(strcmp(setting, "yes") == 0);
    }
}

static int run_checks(void)
{
    ace_wifi_state_t start = state_now();
    test_status();
    test_bad_arguments();
    if (start == ACE_WIFI_OFF) {
        CHECK(ace_wifi_on() == 0 || errno == ENOENT);
    }
    test_scan();
    test_off_on();
    if (start == ACE_WIFI_OFF)
        ace_wifi_off();
    printf("wifitest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: wifitest\n");
        return 2;
    }
    return run_checks();
}
