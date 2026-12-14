// Host tests of the Wi-Fi config app's texts (task 9.4a): wificonf_text.c.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "wificonf_text.h"

static ace_wifi_ap_t ap(const char *ssid, int rssi, int ch, bool sec)
{
    ace_wifi_ap_t a = { .rssi = rssi, .channel = ch, .secured = sec };
    snprintf(a.ssid, sizeof a.ssid, "%s", ssid);
    return a;
}

static void test_rows(void)
{
    ace_wifi_ap_t in[] = { ap("a", -40, 1, true), ap("", -45, 2, false), ap("b", -50, 3, false),
                           ap("a", -30, 6, false), ap("c", -60, 11, true), ap("b", -70, 4, true) };
    ace_wifi_ap_t out[8];
    int n = wc_rows(in, 6, out, 8);
    assert(n == 3);
    assert(strcmp(out[0].ssid, "a") == 0 && out[0].rssi == -30 && out[0].channel == 6
           && !out[0].secured);                 // the stronger copy, in the first one's place
    assert(strcmp(out[1].ssid, "b") == 0 && out[1].rssi == -50 && out[1].channel == 3);
    assert(strcmp(out[2].ssid, "c") == 0);
    assert(wc_rows(in, 6, out, 2) == 2);        // max respected
    assert(wc_rows(in, 0, out, 8) == 0);
    assert(wc_rows(in, 6, out, 0) == 0);
}

static void test_row_text(void)
{
    char buf[WC_ROW_MAX];
    ace_wifi_ap_t a = ap("HomeNet", -52, 6, true);
    wc_row_text(&a, buf, sizeof buf);
    assert(strcmp(buf, "HomeNet" "              " "*  -52  ch 6") == 0);
    a = ap("Cafe_Free", -71, 1, false);
    wc_row_text(&a, buf, sizeof buf);
    assert(strcmp(buf, "Cafe_Free" "           " "    -71  ch 1") == 0);
    a = ap("x", -9, 13, false);
    wc_row_text(&a, buf, sizeof buf);
    assert(strcmp(buf, "x" "                    " "    -9  ch13") == 0);
    a = ap("0123456789012345678901234567890A", -80, 11, true);   // 32 bytes
    wc_row_text(&a, buf, sizeof buf);
    assert(strcmp(buf, "01234567890123456789 *  -80  ch11") == 0);
    a = ap("aaaaaaaaaaaaaaaaaaa\xc3\xa9\xc3\xa9", -80, 11, true);   // 21 characters: the last cut whole
    wc_row_text(&a, buf, sizeof buf);
    assert(strlen(buf) == 20 + 1 + 13 && strstr(buf, " *  -80  ch11") != NULL);
}

static void test_status(void)
{
    char l[WC_LINES][WC_LINE_MAX];
    ace_wifi_status_t st = { .state = ACE_WIFI_CONNECTED, .ssid = "HomeNet", .rssi = -52,
                             .ip = 0x1401A8C0, .mac = { 0x24, 0x0a, 0xc4, 0x02, 0x04, 0xAB } };
    int n = wc_status_lines(&st, l);
    assert(n == 3);
    assert(strcmp(l[0], "Status: Connected to HomeNet") == 0);
    assert(strcmp(l[1], "IP 192.168.1.20   Signal -52 dBm") == 0);
    assert(strcmp(l[2], "MAC 24:0a:c4:02:04:ab") == 0);

    strcpy(st.last_error, "wrong password");
    assert(wc_status_lines(&st, l) == 4 && strcmp(l[3], "Error: wrong password") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_CONNECTING, .ssid = "Net" };
    n = wc_status_lines(&st, l);
    assert(n == 2 && strcmp(l[0], "Status: Connecting to Net...") == 0
           && strcmp(l[1], "MAC 00:00:00:00:00:00") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_OFF, .ssid = "Net" };
    assert(wc_status_lines(&st, l) == 2 && strcmp(l[0], "Status: Off") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_IDLE, .ssid = "Net" };
    assert(wc_status_lines(&st, l) == 2 && strcmp(l[0], "Status: Idle") == 0);
    st.ssid[0] = '\0';
    assert(strcmp((wc_status_lines(&st, l), l[0]), "Status: Idle, no network saved") == 0);

    // A 32-byte SSID doesn't fit the line: cut, still a string.
    st = (ace_wifi_status_t){ .state = ACE_WIFI_CONNECTING };
    memset(st.ssid, 'z', 32);
    wc_status_lines(&st, l);
    assert(strlen(l[0]) < WC_LINE_MAX && strncmp(l[0], "Status: Connecting to zzz", 25) == 0);
}

static void test_errors(void)
{
    assert(strcmp(wc_scan_error(ENETDOWN), "Wi-Fi is off") == 0);
    assert(strcmp(wc_scan_error(EBUSY), "Busy connecting; press Scan again") == 0);
    assert(strcmp(wc_scan_error(ETIMEDOUT), "No answer from the radio") == 0);
    assert(strcmp(wc_scan_error(ENODEV), "No Wi-Fi on this board") == 0);
    assert(strcmp(wc_scan_error(EINTR), strerror(EINTR)) == 0);
    assert(strstr(wc_save_warning(ENOENT), "no SD card") != NULL);
    assert(strstr(wc_save_warning(EIO), "couldn't be saved") != NULL);
    assert(wc_save_warning(EINVAL) == NULL && wc_save_warning(0) == NULL);
}

int main(void)
{
    test_rows();
    test_row_text();
    test_status();
    test_errors();
    printf("test_wificonf: all passed\n");
    return 0;
}
