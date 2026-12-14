// wifi: the terminal front end for Wi-Fi (task 8.2; <ace/wifi.h>).
//
//   wifi [status]              state, network, addresses (stands in for ifconfig)
//   wifi scan                  the networks around, strongest first
//   wifi connect [SSID [PASS]] join a network; with no SSID, pick from a scan;
//                              without PASS, ask for it (echo off) if secured
//   wifi on | off | forget
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include <ace/config.h>
#include <ace/wifi.h>

#define WAIT_SECONDS 20   // connect and on wait this long for an address

static int usage(void)
{
    fprintf(stderr, "usage: wifi [status | scan | connect [SSID [PASS]] | on | off | forget]\n");
    return 2;
}

static const char *state_name(ace_wifi_state_t state)
{
    static const char *const names[] = { "off", "idle", "connecting", "connected" };
    return (unsigned)state < 4 ? names[state] : "?";
}

static const char *ip_text(uint32_t ip, char buf[16])
{
    const uint8_t *b = (const uint8_t *)&ip;
    snprintf(buf, 16, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return buf;
}

// The radio switched but the setting could not be saved (no SD card): a
// warning, not a failure. Any other error is reported and returned as 1.
static int result(const char *what, int r)
{
    if (r == 0)
        return 0;
    if (errno == ENOENT) {
        fprintf(stderr, "wifi: warning: not saved, won't last a reboot (no SD card?)\n");
        return 0;
    }
    fprintf(stderr, "wifi: %s: %s\n", what, strerror(errno));
    return 1;
}

// --- status

static int cmd_status(void)
{
    ace_wifi_status_t st;
    if (ace_wifi_status(&st) != 0) {
        fprintf(stderr, "wifi: status: %s\n", strerror(errno));
        return 1;
    }
    char ip[16], host[64];
    if (ace_config_get("wifi", "hostname", "ace-of-clubs", host, sizeof host) != 0)
        strcpy(host, "ace-of-clubs");
    printf("state      %s\n", state_name(st.state));
    printf("network    %s\n", st.ssid[0] != '\0' ? st.ssid : "(none)");
    printf("hostname   %s\n", host);
    printf("mac        %02x:%02x:%02x:%02x:%02x:%02x\n", st.mac[0], st.mac[1], st.mac[2],
           st.mac[3], st.mac[4], st.mac[5]);
    if (st.state == ACE_WIFI_CONNECTED) {
        printf("signal     %d dBm, channel %d\n", st.rssi, st.channel);
        printf("address    %s\n", ip_text(st.ip, ip));
        printf("netmask    %s\n", ip_text(st.netmask, ip));
        printf("gateway    %s\n", ip_text(st.gateway, ip));
        printf("dns        %s\n", ip_text(st.dns, ip));
    }
    if (st.last_error[0] != '\0')
        printf("last error %s\n", st.last_error);
    return 0;
}

// --- scan

static ace_wifi_ap_t aps[ACE_WIFI_SCAN_MAX];

// Scan into aps; the count found (may exceed the table) or -1 with the error
// printed. A connect in progress refuses a scan (EBUSY): once more after 1 s.
static int scan(void)
{
    int n = ace_wifi_scan(aps, ACE_WIFI_SCAN_MAX);
    if (n < 0 && errno == EBUSY) {
        sleep(1);
        n = ace_wifi_scan(aps, ACE_WIFI_SCAN_MAX);
    }
    if (n < 0)
        fprintf(stderr, "wifi: scan: %s\n", strerror(errno));
    return n;
}

static void print_list(int n)
{
    int shown = n < ACE_WIFI_SCAN_MAX ? n : ACE_WIFI_SCAN_MAX;
    for (int i = 0; i < shown; i++)
        printf("%2d  %d dBm  ch %2d  %s  %s\n", i + 1, aps[i].rssi, aps[i].channel,
               aps[i].secured ? "secured" : "open   ",
               aps[i].ssid[0] != '\0' ? aps[i].ssid : "(hidden)");
    if (n > shown)
        printf("(%d more not shown)\n", n - shown);
}

static int cmd_scan(void)
{
    int n = scan();
    if (n < 0)
        return 1;
    if (n == 0)
        printf("no networks found\n");
    else
        print_list(n);
    return 0;
}

// --- reading lines

// Print prompt, read a line from stdin into buf (newline stripped). With
// echo off and stdin a terminal, typing is not shown. False at EOF.
static bool read_line(const char *prompt, bool echo, char *buf, size_t size)
{
    struct termios saved, quiet;
    bool muted = false;
    if (!echo && isatty(0) && tcgetattr(0, &saved) == 0) {
        quiet = saved;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        muted = tcsetattr(0, TCSANOW, &quiet) == 0;
    }
    if (isatty(0)) {
        fputs(prompt, stdout);
        fflush(stdout);
    }
    bool ok = fgets(buf, (int)size, stdin) != NULL;
    if (muted) {
        tcsetattr(0, TCSANOW, &saved);
        putchar('\n');
    }
    if (ok)
        buf[strcspn(buf, "\r\n")] = '\0';
    return ok;
}

// The user's pick from the list printed by print_list: an index, or -1.
static int pick(int shown)
{
    char line[16];
    if (!read_line("network number: ", true, line, sizeof line))
        return -1;
    char *end;
    long k = strtol(line, &end, 10);
    if (end == line || *end != '\0' || k < 1 || k > shown)
        return -1;
    return (int)k - 1;
}

// --- connecting

// Wait for the outcome of a connect or on: 0 connected, 1 failed or timed out.
// Ctrl-C ends the process (130); the kernel keeps trying.
static int wait_connected(void)
{
    for (int i = 0; i < WAIT_SECONDS * 2; i++) {
        ace_wifi_status_t st;
        if (ace_wifi_status(&st) != 0) {
            fprintf(stderr, "wifi: status: %s\n", strerror(errno));
            return 1;
        }
        if (st.state == ACE_WIFI_CONNECTED) {
            char ip[16];
            printf("connected: %s\n", ip_text(st.ip, ip));
            return 0;
        }
        if (st.state == ACE_WIFI_IDLE && st.last_error[0] != '\0') {
            fprintf(stderr, "wifi: %s\n", st.last_error);
            return 1;
        }
        if (st.state == ACE_WIFI_OFF) {
            fprintf(stderr, "wifi: radio is off\n");
            return 1;
        }
        usleep(500000);
    }
    fprintf(stderr, "wifi: still trying in the background; see 'wifi'\n");
    return 1;
}

static int cmd_connect(int argc, char **argv)
{
    char ssid[ACE_WIFI_SSID_MAX + 1];
    char password[ACE_WIFI_PASSWORD_MAX + 2];   // room to see "too long"
    bool ask = true;                            // whether to prompt for the password
    const char *pass = NULL;

    if (argc >= 1) {
        if (strlen(argv[0]) > ACE_WIFI_SSID_MAX) {
            fprintf(stderr, "wifi: network name is over %d bytes\n", ACE_WIFI_SSID_MAX);
            return 1;
        }
        strcpy(ssid, argv[0]);
        if (argc == 2) {
            pass = argv[1];
            ask = false;
        }
    } else {
        int n = scan();
        if (n < 0)
            return 1;
        if (n == 0) {
            printf("no networks found\n");
            return 1;
        }
        print_list(n);
        int shown = n < ACE_WIFI_SCAN_MAX ? n : ACE_WIFI_SCAN_MAX;
        int k = pick(shown);
        if (k < 0) {
            fprintf(stderr, "wifi: no network chosen\n");
            return 1;
        }
        if (aps[k].ssid[0] == '\0') {
            fprintf(stderr, "wifi: a hidden network can't be picked; use 'wifi connect SSID'\n");
            return 1;
        }
        strcpy(ssid, aps[k].ssid);
        ask = aps[k].secured;
        if (!ask)
            pass = "";
    }
    if (ask) {
        if (!read_line("password: ", false, password, sizeof password))
            password[0] = '\0';
        pass = password;
    }

    printf("connecting to %s...\n", ssid);
    int r = ace_wifi_connect(ssid, pass);
    int saved_errno = errno;
    memset(password, 0, sizeof password);
    errno = saved_errno;
    if (r != 0 && errno == EINVAL) {
        fprintf(stderr, "wifi: password must be %d to %d characters\n", ACE_WIFI_PASSWORD_MIN,
                ACE_WIFI_PASSWORD_MAX);
        return 1;
    }
    if (result("connect", r) != 0)
        return 1;
    return wait_connected();
}

static int cmd_on(void)
{
    if (result("on", ace_wifi_on()) != 0)
        return 1;
    ace_wifi_status_t st;
    if (ace_wifi_status(&st) == 0 && st.ssid[0] == '\0') {
        printf("wifi: on (no network saved; use 'wifi connect')\n");
        return 0;
    }
    return wait_connected();
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "status";
    if (strcmp(cmd, "status") == 0 && argc <= 2)
        return cmd_status();
    if (strcmp(cmd, "scan") == 0 && argc == 2)
        return cmd_scan();
    if (strcmp(cmd, "connect") == 0 && argc <= 4)
        return cmd_connect(argc - 2, argv + 2);
    if (strcmp(cmd, "on") == 0 && argc == 2)
        return cmd_on();
    if (strcmp(cmd, "off") == 0 && argc == 2)
        return result("off", ace_wifi_off());
    if (strcmp(cmd, "forget") == 0 && argc == 2)
        return result("forget", ace_wifi_forget());
    return usage();
}
