// Host unit tests for task 9.1.2's plain-C parts: the Start menu
// (wm_startmenu.c: start.menu files, command lines) and the bar's right side
// (wm_status.c: the clock's text, the Wi-Fi drop-down). Run with `make test`
// in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wm_menu.h"
#include "wm_startmenu.h"
#include "wm_status.h"

// ---- Start menu -------------------------------------------------------------

static char logged[4096];

static void log_line(void *ctx, const char *line)
{
    (void)ctx;
    strcat(logged, line);
    strcat(logged, "\n");
}

static wm_start_menu sm;

static void build2(const char *sys, const char *sd, bool quit)
{
    logged[0] = '\0';
    wm_start_file f[2] = {
        { "/sys/etc/start.menu", sys, sys != NULL ? strlen(sys) : 0 },
        { "/sd/etc/start.menu", sd, sd != NULL ? strlen(sd) : 0 },
    };
    assert(wm_start_build(&sm, f, 2, quit, log_line, NULL) == 0);
}

// The built items pass the menus' own checks.
static void check_valid(void)
{
    static uint8_t buf[WM_MENU_ITEMS_MAX * (WM_MENU_ITEM_FIXED + WM_MENU_LABEL_MAX + 1)];
    int len = wm_menu_encode(sm.items, (size_t)sm.n, buf, sizeof buf);
    assert(len > 0);
    wm_menu *m;
    char why[128];
    int r = wm_menu_parse(buf, (size_t)len, (uint16_t)sm.n, &m, why, sizeof why);
    if (r != 0)
        printf("refused: %s\n", why);
    assert(r == 0);
    wm_menu_free(m);
}

static void expect(int i, int depth, int flags, int id, const char *label)
{
    const wm_menu_item *it = &sm.items[i];
    if (it->depth != depth || it->flags != flags || it->id != id || strcmp(it->label, label) != 0)
        fprintf(stderr, "item %d: %d %d %d \"%s\"\n", i, it->depth, it->flags, it->id, it->label);
    assert(it->depth == depth && it->flags == flags && it->id == id
           && strcmp(it->label, label) == 0);
}

static void test_start_fixed_items(void)
{
    build2(NULL, NULL, true);   // both missing
    assert(sm.n == 6 && logged[0] == '\0');
    expect(0, 0, 0, 0, "Ace of Clubs");
    expect(1, 1, 0, WM_START_ABOUT, "About Ace of Clubs");
    expect(2, 1, WM_MENU_SEPARATOR, 0, "");
    expect(3, 1, 0, WM_START_QUIT, "Quit GUI");
    expect(4, 1, 0, WM_START_RESTART, "Restart...");
    expect(5, 1, 0, WM_START_TURN_OFF, "Turn off...");
    check_valid();
    wm_start_free(&sm);

    build2("", "# only a comment\n", false);   // started with -s: no Quit GUI
    assert(sm.n == 5);
    expect(3, 1, 0, WM_START_RESTART, "Restart...");
    check_valid();
    wm_start_free(&sm);
}

static void test_start_entries(void)
{
    build2("# The built-in programs\n"
           "\n"
           "Clock = /sys/clock -24\n"
           "  ; another comment\n"
           "-\n"
           "[Demos]\n"
           "WM demo = /sys/tests/wmdemo\n"
           "  Spaced   =   /sys/x  a  b  \n"
           "[Games]\n"
           "- \n"
           "Tetris = /sys/tetris\n",
           NULL, true);
    assert(logged[0] == '\0');
    expect(3, 1, 0, WM_START_PROGRAM + 0, "Clock");
    expect(4, 1, WM_MENU_SEPARATOR, 0, "");
    expect(5, 1, 0, 0, "Demos");
    expect(6, 2, 0, WM_START_PROGRAM + 1, "WM demo");
    expect(7, 2, 0, WM_START_PROGRAM + 2, "Spaced");
    expect(8, 1, 0, 0, "Games");
    expect(9, 2, WM_MENU_SEPARATOR, 0, "");
    expect(10, 2, 0, WM_START_PROGRAM + 3, "Tetris");
    expect(11, 1, WM_MENU_SEPARATOR, 0, "");
    expect(12, 1, 0, WM_START_QUIT, "Quit GUI");
    assert(sm.n == 15 && sm.programs == 4);
    assert(strcmp(wm_start_command(&sm, WM_START_PROGRAM + 0), "/sys/clock -24") == 0);
    assert(strcmp(wm_start_command(&sm, WM_START_PROGRAM + 2), "/sys/x  a  b") == 0);
    assert(wm_start_command(&sm, WM_START_PROGRAM + 4) == NULL);
    assert(wm_start_command(&sm, WM_START_QUIT) == NULL);
    check_valid();
    wm_start_free(&sm);
}

static void test_start_sd_appended(void)
{
    build2("Top = /sys/top\r\n[Demos]\r\nA = /sys/a\r\n",
           "Mine = /sd/bin/mine\n[Tools]\nT = /sd/t\n[Demos]\nB = /sd/b\n", true);
    assert(logged[0] == '\0');
    expect(3, 1, 0, WM_START_PROGRAM + 0, "Top");
    expect(4, 1, 0, WM_START_PROGRAM + 1, "Mine");
    expect(5, 1, 0, 0, "Demos");
    expect(6, 2, 0, WM_START_PROGRAM + 2, "A");
    expect(7, 2, 0, WM_START_PROGRAM + 3, "B");
    expect(8, 1, 0, 0, "Tools");
    expect(9, 2, 0, WM_START_PROGRAM + 4, "T");
    assert(strcmp(wm_start_command(&sm, WM_START_PROGRAM + 0), "/sys/top") == 0);   // CR gone
    assert(strcmp(wm_start_command(&sm, WM_START_PROGRAM + 3), "/sd/b") == 0);
    check_valid();
    wm_start_free(&sm);
}

// "[]" is a run of top-level entries where it appears (the file's order).
static void test_start_top_level_run(void)
{
    build2("First = /sys/first\n[Games]\nSnake = /sys/snake\n[]\nSettings = /sys/settings\n"
           "[Games]\nDrop = /sys/drop\n",
           "[]\nMine = /sd/mine\n", true);
    assert(logged[0] == '\0');
    expect(3, 1, 0, WM_START_PROGRAM + 0, "First");
    expect(4, 1, 0, 0, "Games");
    expect(5, 2, 0, WM_START_PROGRAM + 1, "Snake");
    expect(6, 2, 0, WM_START_PROGRAM + 2, "Drop");
    expect(7, 1, 0, WM_START_PROGRAM + 3, "Settings");
    expect(8, 1, 0, WM_START_PROGRAM + 4, "Mine");   // the "[]" of the SD file joins it
    check_valid();
    wm_start_free(&sm);
}

static void test_start_bad_lines(void)
{
    char long_label[60];
    memset(long_label, 'x', 41);
    strcpy(long_label + 41, " = /sys/x\n");
    char text[512];
    snprintf(text, sizeof text,
             "Good = /sys/good\n"
             "no equals here\n"
             " = /sys/nolabel\n"
             "%s"
             "Nothing =   \n"
             "[too long name xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx]\n"
             "Hidden = /sys/hidden\n"
             "[Empty]\n"
             "-\n",
             long_label);
    build2(NULL, text, true);
    assert(strstr(logged, "/sd/etc/start.menu:2: no '=' (Label = command); line skipped\n"));
    assert(strstr(logged, "/sd/etc/start.menu:3: an empty label; line skipped\n"));
    assert(strstr(logged, "/sd/etc/start.menu:4: a label of 41 bytes, over 40; line skipped\n"));
    assert(strstr(logged, "/sd/etc/start.menu:5: an empty command; line skipped\n"));
    assert(strstr(logged, "/sd/etc/start.menu:6: a section name of 57 bytes, over 40; line skipped\n"));
    assert(strstr(logged, "[Empty] has no entries; left out\n"));
    assert(sm.programs == 1);   // Good only: Hidden was in the bad section
    expect(3, 1, 0, WM_START_PROGRAM, "Good");
    expect(4, 1, WM_MENU_SEPARATOR, 0, "");
    check_valid();
    wm_start_free(&sm);
}

static void test_start_limits(void)
{
    // 300 top-level entries: 255 items in all, the fixed ones kept.
    size_t size = 300 * 32;
    char *text = malloc(size), *at = text;
    for (int i = 0; i < 300; i++)
        at += sprintf(at, "P%d = /sys/p%d\n", i, i);
    build2(text, NULL, true);
    assert(sm.n == WM_MENU_ITEMS_MAX);
    assert(strstr(logged, "more than 255 menu items; the rest left out\n"));
    assert(strchr(logged, '\n') == logged + strlen(logged) - 1);   // one line
    expect(WM_MENU_ITEMS_MAX - 1, 1, 0, WM_START_TURN_OFF, "Turn off...");
    expect(WM_MENU_ITEMS_MAX - 4, 1, WM_MENU_SEPARATOR, 0, "");
    check_valid();
    wm_start_free(&sm);

    // A section that starts where there's no room goes whole.
    at = text;
    for (int i = 0; i < 248; i++)
        at += sprintf(at, "P%d = /sys/p%d\n", i, i);
    strcpy(at, "[Late]\nL = /sys/l\n");
    build2(text, NULL, true);
    assert(strstr(logged, "the rest left out"));
    for (int i = 0; i < sm.n; i++)
        assert(strcmp(sm.items[i].label, "Late") != 0);
    check_valid();
    wm_start_free(&sm);
    free(text);
}

static void test_split(void)
{
    char *argv[WM_START_ARGS_MAX + 1];
    char why[64];
    char a[] = "/sys/tests/wmdemo";
    assert(wm_start_split(a, argv, why, sizeof why) == 1 && strcmp(argv[0], a) == 0
           && argv[1] == NULL);
    char b[] = "  /sys/x \t a\t\tbb   c  ";
    assert(wm_start_split(b, argv, why, sizeof why) == 4);
    assert(strcmp(argv[0], "/sys/x") == 0 && strcmp(argv[1], "a") == 0
           && strcmp(argv[2], "bb") == 0 && strcmp(argv[3], "c") == 0 && argv[4] == NULL);
    char c[] = "wmdemo -x";
    assert(wm_start_split(c, argv, why, sizeof why) == -EINVAL);
    assert(strcmp(why, "not an absolute path: wmdemo") == 0);
    char d[] = " \t ";
    assert(wm_start_split(d, argv, why, sizeof why) == -EINVAL);
    char e[128] = "/x";
    for (int i = 0; i < WM_START_ARGS_MAX; i++)
        strcat(e, " a");
    assert(wm_start_split(e, argv, why, sizeof why) == -E2BIG);
}

// ---- The bar's right side ---------------------------------------------------

static time_t at_utc(int y, int mo, int d, int h, int mi, int s)
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h,
                     .tm_min = mi, .tm_sec = s };
    return timegm(&tm);
}

static void test_clock(void)
{
    char buf[64];
    time_t t = at_utc(2026, 12, 7, 14, 32, 5);
    struct tm tm;
    gmtime_r(&t, &tm);
    wm_clock_text(t, &tm, "%H:%M", buf, sizeof buf);
    assert(strcmp(buf, "14:32") == 0);
    wm_clock_text(t, &tm, "%I:%M %p", buf, sizeof buf);
    assert(strcmp(buf, "02:32 PM") == 0);
    wm_clock_text(t, &tm, "", buf, sizeof buf);   // an empty format: the default
    assert(strcmp(buf, "14:32") == 0);
    time_t early = at_utc(2025, 12, 31, 23, 59, 59);
    gmtime_r(&early, &tm);
    assert(!wm_clock_is_set(early) && wm_clock_is_set(at_utc(2026, 1, 1, 0, 0, 0)));
    wm_clock_text(early, &tm, "%H:%M", buf, sizeof buf);
    assert(strcmp(buf, "--:--") == 0);
    // The next redraw: at the next minute, or the next second with %S.
    assert(wm_clock_next_ms(t, 0, "%H:%M") == 55000);
    assert(wm_clock_next_ms(t, 250, "%H:%M") == 54750);
    assert(wm_clock_next_ms(t, 250, "%H:%M:%S") == 750);
}

static void test_wifi_lines(void)
{
    char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX];
    ace_wifi_status_t st = { .state = ACE_WIFI_CONNECTED, .ssid = "home", .rssi = -61,
                             .ip = 0x0201A8C0 };   // 192.168.1.2 in network order
    int n = wm_wifi_lines(&st, lines);
    assert(n == 4);
    assert(strcmp(lines[0], "home") == 0 && strcmp(lines[1], "Connected") == 0);
    assert(strcmp(lines[2], "IP 192.168.1.2") == 0 && strcmp(lines[3], "Signal -61 dBm") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_CONNECTING, .ssid = "home",
                              .last_error = "wrong password" };
    n = wm_wifi_lines(&st, lines);
    assert(n == 3 && strcmp(lines[1], "Connecting...") == 0
           && strcmp(lines[2], "wrong password") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_OFF, .ssid = "home" };
    n = wm_wifi_lines(&st, lines);
    assert(n == 2 && strcmp(lines[1], "Off") == 0);

    st = (ace_wifi_status_t){ .state = ACE_WIFI_IDLE };
    n = wm_wifi_lines(&st, lines);
    assert(n == 2 && strcmp(lines[0], "No network saved") == 0 && strcmp(lines[1], "Idle") == 0);
}

static void check_items(const ace_wifi_status_t *st, int lines_n)
{
    char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX];
    wm_menu_item items[WM_WIFI_ITEMS];
    int n = wm_wifi_items(st, lines, items, WM_WIFI_ITEMS);
    assert(n == lines_n + 3);
    assert(items[0].depth == 0 && strcmp(items[0].label, "Wi-Fi") == 0);
    for (int i = 1; i <= lines_n; i++)
        assert(items[i].depth == 1 && (items[i].flags & WM_MENU_DISABLED));
    assert(items[n - 2].depth == 1 && (items[n - 2].flags & WM_MENU_SEPARATOR));
    assert(items[n - 1].id == WM_WIFI_CONFIGURE && items[n - 1].flags == 0
           && strcmp(items[n - 1].label, "Configure...") == 0);
    static uint8_t buf[WM_MENU_ITEMS_MAX * (WM_MENU_ITEM_FIXED + WM_MENU_LABEL_MAX + 1)];
    int len = wm_menu_encode(items, (size_t)n, buf, sizeof buf);
    assert(len > 0);
    wm_menu *m;
    char why[128];
    assert(wm_menu_parse(buf, (size_t)len, (uint16_t)n, &m, why, sizeof why) == 0);
    wm_menu_free(m);
}

static void test_wifi_items(void)
{
    ace_wifi_status_t st = { .state = ACE_WIFI_CONNECTED, .ssid = "home", .rssi = -61, .ip = 1 };
    check_items(&st, 4);
    st = (ace_wifi_status_t){ .state = ACE_WIFI_OFF, .ssid = "home" };
    check_items(&st, 2);
    st = (ace_wifi_status_t){ .state = ACE_WIFI_IDLE };
    check_items(&st, 2);
    st = (ace_wifi_status_t){ .state = ACE_WIFI_CONNECTING, .ssid = "x", .last_error = "wrong password" };
    check_items(&st, 3);
    st = (ace_wifi_status_t){ .state = ACE_WIFI_CONNECTED, .ssid = "x", .last_error = "e" };
    check_items(&st, 5);
}

static void test_about_text(void)
{
    char buf[32];
    wm_ip_text(0x0A01A8C0, buf, sizeof buf);
    assert(strcmp(buf, "192.168.1.10") == 0);
    wm_uptime_text(42, buf, sizeof buf);
    assert(strcmp(buf, "Up 42 s") == 0);
    wm_uptime_text(185, buf, sizeof buf);
    assert(strcmp(buf, "Up 3 min") == 0);
    wm_uptime_text(2 * 3600 + 5 * 60 + 9, buf, sizeof buf);
    assert(strcmp(buf, "Up 2 h 05 min") == 0);
    wm_uptime_text(3 * 86400 + 4 * 3600 + 59, buf, sizeof buf);
    assert(strcmp(buf, "Up 3 d 4 h") == 0);
}

int main(void)
{
    test_start_fixed_items();
    test_start_entries();
    test_start_sd_appended();
    test_start_top_level_run();
    test_start_bad_lines();
    test_start_limits();
    test_split();
    test_clock();
    test_wifi_lines();
    test_wifi_items();
    test_about_text();
    printf("test_wm_start: all passed\n");
    return 0;
}
