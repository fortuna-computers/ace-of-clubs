// wificonf: the window version of `wifi` (task 9.4a). Status, scan, pick a
// network, password, Wi-Fi on/off, forget. The WM's Wi-Fi drop-down opens it
// ("Configure..."); it is not in the Start menu. Needs the window manager.
//
//   wificonf
//
// The scan blocks for about 2 s, so it runs in a thread that reports through a
// pipe watched by the UI loop; the window stays live meanwhile.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "ui.h"
#include "wificonf_text.h"

#define WIN_W 300
#define WIN_H 290
#define MARGIN 8
#define LINE_H 16
#define STATUS_MS 1000
#define PASSWORD_BUF 128          // room to type more than the 63 allowed, to say so

static struct {
    ui_window *win;
    ui_widget *lines[WC_LINES];
    ui_widget *on, *forget, *list, *scan, *connect;
    int pipe_r, pipe_w;
    bool scanning;
    bool have_status;             // ace_wifi_status worked at the last tick
    ace_wifi_status_t st;
    ace_wifi_ap_t rows[ACE_WIFI_SCAN_MAX];
    int nrows;
} app = { .pipe_r = -1, .pipe_w = -1 };

static ace_wifi_ap_t scan_buf[ACE_WIFI_SCAN_MAX];   // the thread's; read after it reports

// ---- Messages ---------------------------------------------------------------------

static void say(const char *text, unsigned icon)
{
    ui_message_box_run(app.win, "Wi-Fi", text, UI_MB_OK | icon);
}

// What failed (errno) after a call that switches the radio and saves the
// setting: "Done, but ..." when only the saving failed.
static void say_failed(const char *verb)
{
    char text[160];
    const char *warn = wc_save_warning(errno);
    if (warn != NULL)
        snprintf(text, sizeof text, "Done, %s.", warn);
    else
        snprintf(text, sizeof text, "Couldn't %s: %s", verb, strerror(errno));
    say(text, warn != NULL ? UI_MB_WARNING : UI_MB_ERROR);
}

// ---- Status -----------------------------------------------------------------------

static void set_label(ui_widget *w, const char *text)
{
    const char *old = ui_widget_text(w);
    if (old == NULL || strcmp(old, text) != 0)
        ui_widget_set_text(w, text);
}

static void update_enables(void)
{
    bool on = app.have_status && app.st.state != ACE_WIFI_OFF;
    int sel = ui_list_selected(app.list);
    bool real = sel >= 0 && ui_list_data(app.list, sel) >= 0;
    ui_widget_enable(app.on, app.have_status);
    ui_widget_enable(app.forget, app.have_status && app.st.ssid[0] != '\0');
    ui_widget_enable(app.scan, on && !app.scanning);
    ui_widget_enable(app.connect, on && !app.scanning && real);
}

static void status_tick(int id, void *user)
{
    (void)id;
    (void)user;
    char lines[WC_LINES][WC_LINE_MAX];
    int n = 0;
    app.have_status = ace_wifi_status(&app.st) == 0;
    if (app.have_status) {
        n = wc_status_lines(&app.st, lines);
        ui_check_set(app.on, app.st.state != ACE_WIFI_OFF);
    } else {
        snprintf(lines[n++], WC_LINE_MAX, "Status: %s", errno == ENODEV
                 ? "No Wi-Fi on this board" : strerror(errno));
    }
    for (int i = 0; i < WC_LINES; i++)
        set_label(app.lines[i], i < n ? lines[i] : "");
    update_enables();
}

// ---- The network list ---------------------------------------------------------------

static void list_placeholder(const char *text)
{
    ui_list_clear(app.list);
    ui_list_add(app.list, text, -1);
    app.nrows = 0;
}

static void *scan_thread(void *arg)
{
    (void)arg;
    int result = ace_wifi_scan(scan_buf, ACE_WIFI_SCAN_MAX);
    if (result < 0)
        result = -errno;
    if (write(app.pipe_w, &result, sizeof result) != (ssize_t)sizeof result)
        fprintf(stderr, "wificonf: scan result lost: %s\n", strerror(errno));
    return NULL;
}

static void start_scan(void)
{
    if (app.scanning)
        return;
    pthread_t t;
    app.scanning = true;
    list_placeholder("Scanning...");
    if (pthread_create(&t, NULL, scan_thread, NULL) != 0) {
        app.scanning = false;
        list_placeholder("Can't start a scan");
    } else {
        pthread_detach(t);
    }
    update_enables();
}

static void on_scan_done(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    int result;
    if (read(fd, &result, sizeof result) != (ssize_t)sizeof result)
        return;
    app.scanning = false;
    ui_list_clear(app.list);
    app.nrows = 0;
    if (result < 0) {
        list_placeholder(wc_scan_error(-result));
    } else {
        int n = result < ACE_WIFI_SCAN_MAX ? result : ACE_WIFI_SCAN_MAX;   // may find more than fit
        app.nrows = wc_rows(scan_buf, n, app.rows, ACE_WIFI_SCAN_MAX);
        for (int i = 0; i < app.nrows; i++) {
            char text[WC_ROW_MAX];
            wc_row_text(&app.rows[i], text, sizeof text);
            ui_list_add(app.list, text, i);
        }
        if (app.nrows == 0)
            list_placeholder("No networks found");
    }
    update_enables();
}

// ---- Actions ----------------------------------------------------------------------

static void connect_selected(void)
{
    int sel = ui_list_selected(app.list);
    intptr_t row = sel >= 0 ? ui_list_data(app.list, sel) : -1;
    if (row < 0 || row >= app.nrows)
        return;
    const ace_wifi_ap_t ap = app.rows[row];
    char password[PASSWORD_BUF] = "";
    if (ap.secured) {
        char prompt[ACE_WIFI_SSID_MAX + 32];
        snprintf(prompt, sizeof prompt, "Password for %s:", ap.ssid);
        if (ui_input_box_run(app.win, "Wi-Fi", prompt, NULL, UI_IB_PASSWORD, password,
                             sizeof password) != UI_ID_OK) {
            memset(password, 0, sizeof password);
            return;
        }
        size_t len = strlen(password);
        if (len < ACE_WIFI_PASSWORD_MIN || len > ACE_WIFI_PASSWORD_MAX) {
            memset(password, 0, sizeof password);
            say("A password has 8 to 63 characters.", UI_MB_WARNING);
            return;
        }
    }
    int r = ace_wifi_connect(ap.ssid, password);
    memset(password, 0, sizeof password);
    if (r < 0)
        say_failed("connect");
    status_tick(0, NULL);
}

static void on_connect(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    connect_selected();
}

static void on_scan(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    start_scan();
}

static void on_list_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    update_enables();
}

static void on_wifi_on(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    bool want = ui_check_get(w);
    if ((want ? ace_wifi_on() : ace_wifi_off()) < 0)
        say_failed(want ? "turn Wi-Fi on" : "turn Wi-Fi off");
    status_tick(0, NULL);   // also puts the box back to the real state
}

static void on_forget(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    char text[ACE_WIFI_SSID_MAX + 80];
    snprintf(text, sizeof text, "Forget %s? The board won't join it again by itself.",
             app.st.ssid);
    if (ui_message_box_run(app.win, "Wi-Fi", text, UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2)
        != UI_ID_YES)
        return;
    if (ace_wifi_forget() < 0)
        say_failed("forget the network");
    status_tick(0, NULL);
}

// ---- Main -------------------------------------------------------------------------

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: wificonf\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "wificonf: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    int fds[2];
    if (pipe(fds) < 0) {
        fprintf(stderr, "wificonf: pipe: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    app.pipe_r = fds[0];
    app.pipe_w = fds[1];

    app.win = ui_window_new("Wi-Fi", WIN_W, WIN_H, 0);
    if (app.win == NULL) {
        fprintf(stderr, "wificonf: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    int inner = WIN_W - 2 * MARGIN, y = MARGIN;
    for (int i = 0; i < WC_LINES; i++, y += LINE_H)
        app.lines[i] = ui_label_new(app.win, MARGIN, y, inner, LINE_H, "");
    y += 4;
    app.on = ui_check_new(app.win, MARGIN, y, 150, 22, "Wi-Fi on");
    app.forget = ui_button_new(app.win, WIN_W - MARGIN - 80, y - 2, 80, 24, "Forget");
    y += 30;
    ui_widget *group = ui_group_new(app.win, MARGIN, y, inner, 150, "Networks");
    app.list = ui_list_new(group, 6, 18, inner - 12, 150 - 24, 0);
    y += 158;
    app.scan = ui_button_new(app.win, MARGIN + 20, y, 100, 24, "Scan");
    app.connect = ui_button_new(app.win, WIN_W - MARGIN - 20 - 110, y, 110, 24, "Connect...");
    if (group == NULL || app.list == NULL || app.on == NULL || app.forget == NULL
        || app.scan == NULL || app.connect == NULL || app.lines[WC_LINES - 1] == NULL) {
        fprintf(stderr, "wificonf: can't make the widgets: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_on(app.on, UI_CHANGED, on_wifi_on, NULL);
    ui_on(app.forget, UI_CLICKED, on_forget, NULL);
    ui_on(app.scan, UI_CLICKED, on_scan, NULL);
    ui_on(app.connect, UI_CLICKED, on_connect, NULL);
    ui_on(app.list, UI_ACTIVATE, on_connect, NULL);
    ui_on(app.list, UI_CHANGED, on_list_changed, NULL);
    ui_watch_fd(app.pipe_r, POLLIN, on_scan_done, NULL);

    status_tick(0, NULL);
    if (app.have_status && app.st.state != ACE_WIFI_OFF)
        start_scan();
    else
        list_placeholder(app.have_status ? wc_scan_error(ENETDOWN) : wc_scan_error(ENODEV));
    ui_timer(STATUS_MS, true, status_tick, NULL);
    ui_widget_focus(app.list);

    ui_run();
    ui_exit();
    return 0;
}
