// weather: forecasts from Open-Meteo for a list of places (task 17.17b). The now band, the
// 48-hour chart (17.17d), a 7-day list and a status line; places are edited in weather_settings.
// Fetching goes through one http_fetcher watched with ui_watch_fd; the newest request wins.
//
//   weather
#include <ace/config.h>
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "http_fetch.h"
#include "ui.h"
#include "weather_api.h"
#include "weather_chart.h"
#include "weather_fmt.h"
#include "weather_icons.h"
#include "weather_places.h"
#include "weather_settings.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/weather.md"
#define API_URL "https://api.open-meteo.com"
#define USER_AGENT "ace-weather/1"
#define FETCH_MAX (256 * 1024)
#define FRESH_S (10 * 60)               // a place shown from memory when fetched less than this ago
#define TIMER_MS (30 * 60 * 1000)       // the shown place is refetched this often
#define WIN_W 640
#define WIN_H 460
#define TB_H 32
#define CHART_H 168                     // the 48-hour chart; hidden when the window is too short for it
#define HID_F5 0x3E
#define DIGITS 6                        // the most characters of the big feels-like number ("-12°")
#define DIGIT_W 16
#define DIGIT_H 24
#define ICON_BIG 32

enum { M_REFRESH = 1, M_SETTINGS, M_QUIT, M_HELP };

// The last forecast of a place, kept by its coordinates, with the units it was asked in.
typedef struct {
    bool used;
    double lat, lon;
    wx_units units;
    time_t fetched;
    wx_forecast f;
} cache_t;

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *dd, *refresh, *big, *icon, *dig[DIGITS], *line[4], *chart, *list, *status;
    int status_h;
    wx_places places;
    char *places_path;          // NULL: no $HOME
    int cur;                    // the shown place, -1: none
    wx_place shown;             // a copy of it, to find it again when the list changes
    bool shown_valid;
    cache_t cache[WX_PLACES_MAX];
    http_fetcher *fetch;
    int msg_fd;
    int seq;                    // the tag of the request wanted; older answers are dropped
    int fetching;               // the place being fetched, -1: none
    struct timespec start;
    char path[128];             // the path of the request in flight, for the log
} app;

// ---- Helpers ------------------------------------------------------------------------------------

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

static long ms_since(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0->tv_sec) * 1000 + (t.tv_nsec - t0->tv_nsec) / 1000000;
}

static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

static wx_units units_now(void)
{
    char v[16];
    ace_config_get("weather", "units", "metric", v, sizeof v);
    return wx_units_parse(v);
}

// The URL's path without the query, for the log ("/v1/forecast"): the query is long and holds
// the place's coordinates.
static void url_path(const char *url, char *out, size_t n)
{
    const char *p = strstr(url, "://");
    p = p != NULL ? strchr(p + 3, '/') : NULL;
    snprintf(out, n, "%.*s", (int)strcspn(p != NULL ? p : url, "?"), p != NULL ? p : url);
}

static cache_t *cache_find(const wx_place *pl)
{
    for (int i = 0; i < WX_PLACES_MAX; i++)
        if (app.cache[i].used && fabs(app.cache[i].lat - pl->lat) < 0.0001 && fabs(app.cache[i].lon - pl->lon) < 0.0001)
            return &app.cache[i];
    return NULL;
}

// A slot for pl: its own, else a free one, else the oldest (places are at most WX_PLACES_MAX,
// so the oldest is one no longer listed).
static cache_t *cache_slot(const wx_place *pl)
{
    cache_t *c = cache_find(pl);
    if (c != NULL)
        return c;
    c = &app.cache[0];
    for (int i = 0; i < WX_PLACES_MAX; i++) {
        if (!app.cache[i].used) {
            c = &app.cache[i];
            break;
        }
        if (app.cache[i].fetched < c->fetched)
            c = &app.cache[i];
    }
    if (c->used)
        wx_forecast_free(&c->f);
    memset(c, 0, sizeof *c);
    c->used = true;
    c->lat = pl->lat;
    c->lon = pl->lon;
    return c;
}

// ---- The window's contents ----------------------------------------------------------------------

// The feels-like text ("21°", "-3°", "–") as big digit images; other characters are skipped, the
// en dash of a missing value shows as '-'.
static void show_big(const char *s)
{
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0' && n < DIGITS; p++) {
        int c = *p;
        if (c == 0xC2 && p[1] == 0xB0) {
            c = 0xB0;
            p++;
        } else if (c == 0xE2 && p[1] != '\0' && p[2] != '\0') {
            c = '-';
            p += 2;
        }
        int slot = wx_digit(c);
        if (slot < 0)
            continue;
        ui_image_set(app.dig[n], slot, DIGIT_W, DIGIT_H);
        ui_widget_show(app.dig[n++], true);
    }
    for (; n < DIGITS; n++)
        ui_widget_show(app.dig[n], false);
}

static void clear_view(const char *message)
{
    ui_widget_set_text(app.big, "");
    show_big("");
    ui_image_set(app.icon, -1, ICON_BIG, ICON_BIG);
    ui_widget_set_text(app.line[0], message);
    for (int i = 1; i < 4; i++)
        ui_widget_set_text(app.line[i], "");
    ui_list_clear(app.list);
    wx_chart_set(app.chart, NULL, 0, 0, WX_METRIC);
}

static void show_forecast(const cache_t *c)
{
    const wx_forecast *f = &c->f;
    const wx_now *n = &f->now;
    wx_units u = c->units;
    char a[48], b[48], d[48], text[192];
    wx_fmt_temp(a, sizeof a, n->feels);
    ui_widget_set_text(app.big, "Feels like");
    show_big(a);
    ui_image_set(app.icon, wx_icon(wx_code_kind(n->code), n->day, ICON_BIG), ICON_BIG, ICON_BIG);

    wx_fmt_temp(a, sizeof a, n->air);
    snprintf(text, sizeof text, "Air %s \xc2\xb7 %s", a, wx_code_text(n->code));
    ui_widget_set_text(app.line[0], text);

    wx_fmt_percent(a, sizeof a, n->humidity);
    wx_fmt_speed(b, sizeof b, n->wind, u);
    wx_fmt_pressure(d, sizeof d, n->pressure);
    snprintf(text, sizeof text, "Humidity %s \xc2\xb7 Wind %s%s%s, gusts %.0f \xc2\xb7 %s", a, b,
             isnan(n->wind_dir) ? "" : " ", isnan(n->wind_dir) ? "" : wx_compass(n->wind_dir),
             isnan(n->gusts) ? 0.0 : n->gusts, d);
    ui_widget_set_text(app.line[1], text);

    if (f->n_days > 0) {
        wx_fmt_clock(a, sizeof a, f->days[0].sunrise, f->utc_offset);
        wx_fmt_clock(b, sizeof b, f->days[0].sunset, f->utc_offset);
        snprintf(text, sizeof text, "Sunrise %s \xc2\xb7 Sunset %s", a, b);
    } else {
        text[0] = '\0';
    }
    ui_widget_set_text(app.line[2], text);

    wx_fmt_clock(a, sizeof a, n->t, f->utc_offset);
    wx_fmt_offset(b, sizeof b, f->utc_offset);
    snprintf(text, sizeof text, "Local time %s (%s)", a, b);
    ui_widget_set_text(app.line[3], text);

    wx_chart_set(app.chart, f->hours, f->n_hours, f->utc_offset, u);
    ui_list_clear(app.list);
    for (int i = 0; i < f->n_days; i++) {
        const wx_day *day = &f->days[i];
        char dn[24], mn[24], mx[24], rain[48], prob[16], wind[24];
        wx_fmt_day(dn, sizeof dn, day->t, n->t, f->utc_offset);
        wx_fmt_temp(mn, sizeof mn, day->feels_min);
        wx_fmt_temp(mx, sizeof mx, day->feels_max);
        wx_fmt_rain(rain, sizeof rain, day->precip, day->snow, u);
        wx_fmt_percent(prob, sizeof prob, day->rain_prob);
        wx_fmt_speed(wind, sizeof wind, day->wind_max, u);
        snprintf(text, sizeof text, "%s\t%s\t%s\t%s\t%s\t%s\t%s", dn, wx_code_text(day->code), mn, mx, rain, prob, wind);
        ui_list_add(app.list, text, i);
        ui_list_set_icon(app.list, i, wx_icon(wx_code_kind(day->code), true, 16));
    }
}

// Show the place app.cur from what is in memory.
static void show_current(void)
{
    if (app.cur < 0) {
        clear_view(app.places_path == NULL ? "No HOME: places cannot be saved" : "No places yet: Weather > Settings...");
        return;
    }
    const cache_t *c = cache_find(&app.places.v[app.cur]);
    if (c == NULL)
        clear_view("Loading...");
    else
        show_forecast(c);
}

static void fill_dropdown(void)
{
    ui_list_clear(app.dd);
    for (int i = 0; i < app.places.n; i++) {
        char name[WX_NAME_MAX + 8];
        snprintf(name, sizeof name, "%s%s", app.places.v[i].name, i == 0 ? " (home)" : "");
        ui_list_add(app.dd, name, i);
    }
    if (app.cur >= 0)
        ui_list_select(app.dd, app.cur, true);
}

// ---- Fetching -----------------------------------------------------------------------------------

static void start_fetch(int place)
{
    if (place < 0 || place >= app.places.n)
        return;
    const wx_place *pl = &app.places.v[place];
    const char *base = getenv("WEATHER_API_URL");
    char *url = wx_url_forecast(base != NULL && base[0] != '\0' ? base : API_URL, pl->lat, pl->lon, units_now());
    if (url == NULL) {
        status("weather: can't build the URL: %s", strerror(errno));
        return;
    }
    http_fetch_clear(app.fetch);                // the latest request wins
    app.seq++;
    if (http_fetch_add(app.fetch, url, app.seq) != 0) {
        status("weather: can't fetch: %s", strerror(errno));
        free(url);
        return;
    }
    url_path(url, app.path, sizeof app.path);
    free(url);
    app.fetching = place;
    clock_gettime(CLOCK_MONOTONIC, &app.start);
    status("Fetching %s...", pl->name);
}

// A place shown: its data when fresh enough, else a fetch (the old data stays meanwhile).
static void select_place(int place)
{
    app.cur = place;
    app.shown_valid = place >= 0;
    if (place >= 0)
        app.shown = app.places.v[place];
    show_current();
    if (place < 0)
        return;
    const cache_t *c = cache_find(&app.places.v[place]);
    if (c != NULL && c->units == units_now() && time(NULL) - c->fetched < FRESH_S) {
        char t[16];
        struct tm tm;
        localtime_r(&c->fetched, &tm);
        strftime(t, sizeof t, "%H:%M", &tm);
        status("Updated %s", t);
        return;
    }
    start_fetch(place);
}

static void got_answer(const http_fetch_result *r)
{
    int place = app.fetching;
    long ms = ms_since(&app.start);
    app.fetching = -1;
    if (place < 0 || place >= app.places.n)
        return;
    const wx_place *pl = &app.places.v[place];
    char err[WX_ERR_MAX + 32] = "";
    wx_forecast f = { 0 };
    if (r->status == 0) {
        snprintf(err, sizeof err, "%s", r->err);
    } else if (r->body == NULL || r->len == 0) {
        snprintf(err, sizeof err, "HTTP %d: empty answer", r->status);
    } else if (wx_parse_forecast(r->body, r->len, &f, err, sizeof err) != 0) {
        if (r->status != 200)
            snprintf(err + strlen(err), sizeof err - strlen(err), " (HTTP %d)", r->status);
    } else if (r->status != 200) {
        wx_forecast_free(&f);
        snprintf(err, sizeof err, "HTTP %d", r->status);
    }
    fprintf(stderr, "weather: GET %s: %d, %zu bytes, %ld ms\n", app.path, r->status, r->len, ms);
    if (err[0] != '\0') {
        fprintf(stderr, "weather: %s: %s\n", app.path, err);
        status("%s: %s%s", pl->name, err, cache_find(pl) != NULL ? " (stale)" : "");
        return;
    }
    cache_t *c = cache_slot(pl);
    wx_forecast_free(&c->f);
    c->f = f;
    c->units = units_now();
    c->fetched = time(NULL);
    if (place == app.cur) {
        show_forecast(c);
        char t[16], line[96];
        struct tm tm;
        localtime_r(&c->fetched, &tm);
        strftime(t, sizeof t, "%H:%M", &tm);
        snprintf(line, sizeof line, "Updated %s \xc2\xb7 %zu KB, %.1f s", t, (r->len + 1023) / 1024, ms / 1000.0);
        status("%s", line);
    }
}

static void on_fetch(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    http_fetch_result r;
    while (http_fetch_next(app.fetch, &r)) {
        if (r.tag == app.seq)
            got_answer(&r);
        free(r.body);
    }
}

// ---- Called by the settings window ----------------------------------------------------------------

static void send_menu(void);
static void select_place(int place);

// The places list changed: rebuild the drop-down; the shown place stays when it is still listed,
// else home is shown.
void weather_places_changed(void)
{
    int found = -1;
    for (int i = 0; app.shown_valid && i < app.places.n; i++)
        if (fabs(app.shown.lat - app.places.v[i].lat) < 0.0001 && fabs(app.shown.lon - app.places.v[i].lon) < 0.0001)
            found = i;
    if (found >= 0)
        app.cur = found;                // the same place, maybe at another index: nothing to fetch
    else
        select_place(app.places.n > 0 ? 0 : -1);
    fill_dropdown();
    send_menu();
}

// weather.units changed: the cached numbers are in the old units.
void weather_units_changed(void)
{
    for (int i = 0; i < WX_PLACES_MAX; i++)
        if (app.cache[i].used) {
            wx_forecast_free(&app.cache[i].f);
            app.cache[i].used = false;
        }
    if (app.cur >= 0)
        start_fetch(app.cur);
}

static void on_timer(int id, void *user)
{
    (void)id;
    (void)user;
    if (app.cur >= 0)
        start_fetch(app.cur);
}

// ---- Menu and events ----------------------------------------------------------------------------

static int spawn_help(void)
{
    char *argv[] = { HELP_PROG, HELP_PAGE, NULL };
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    return err;
}

static void send_menu(void)
{
    unsigned have = app.cur >= 0 ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Weather" },
        { 1, have, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, 0, M_SETTINGS, 0, 0, "Settings..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "Weather Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_REFRESH: start_fetch(app.cur); break;
    case M_SETTINGS: wx_settings_open(&app.places, app.places_path, app.places.n == 0); break;
    case M_QUIT: ui_quit(); break;
    case M_HELP: {
        int err = spawn_help();
        if (err != 0)
            status("Can't start %s: %s", HELP_PROG, strerror(err));
        break;
    }
    default: break;
    }
}

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    start_fetch(app.cur);
}

static void on_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int i = ui_list_selected(app.dd);
    if (i >= 0 && i != app.cur)
        select_place(i);
}

static void layout(int w, int h)
{
    ui_widget_move(app.root, 0, 0, w, h);
    int right = w - 4 - 70;
    ui_widget_move(app.refresh, right, 4, 70, 24);
    ui_widget_move(app.dd, 4, 4, right - 12 > 80 ? right - 12 : 80, 24);
    int y = TB_H + 4;
    int bh = ui_font_height(app.big) + 2;
    int band = bh + DIGIT_H;                    // the caption over the digits, the icon at their left
    ui_widget_move(app.icon, 8, y + (band - ICON_BIG) / 2, ICON_BIG, ICON_BIG);
    int dx = 8 + ICON_BIG + 8;
    ui_widget_move(app.big, dx, y, w - dx - 8, bh);
    for (int i = 0; i < DIGITS; i++)
        ui_widget_move(app.dig[i], dx + i * DIGIT_W, y + bh, DIGIT_W, DIGIT_H);
    y += band + 2;
    int lh = ui_font_height(app.line[0]) + 3;
    for (int i = 0; i < 4; i++, y += lh)
        ui_widget_move(app.line[i], 8, y, w - 16, lh);
    y += 4;
    int chart_h = h - y - app.status_h - 80 >= CHART_H ? CHART_H : 0;   // no room: the list wins
    ui_widget_move(app.chart, 8, y, w - 16, chart_h > 0 ? chart_h : 1);
    ui_widget_show(app.chart, chart_h > 0);
    y += chart_h;
    int lh2 = h - y - app.status_h;
    ui_widget_move(app.list, 0, y, w, lh2 > 40 ? lh2 : 40);
    ui_widget_move(app.status, 4, h - app.status_h + 2, w > 12 ? w - 8 : 4, app.status_h - 3);
}

// The card lost its images (kshell): upload ours again.
static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    wx_icons_upload();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static bool build(void)
{
    int w = WIN_W, h = WIN_H;
    const wm_info *scr = wm_screen();
    if (scr != NULL) {
        if (w > scr->width - 16)
            w = scr->width - 16;
        if (h > scr->height - 64)
            h = scr->height - 64;
    }
    app.win = ui_window_new("Weather", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, ui_default_proc, 0, 0, w, h, 0);
    if (app.root == NULL)
        return false;
    app.dd = ui_dropdown_new(app.root, 4, 4, 200, 24);
    app.refresh = ui_button_new(app.root, 0, 0, 1, 1, "Refresh");
    app.big = ui_label_new(app.root, 0, 0, 1, 0, "");
    app.icon = ui_image_new(app.root, 0, 0, ICON_BIG, ICON_BIG, -1, ICON_BIG, ICON_BIG);
    for (int i = 0; i < DIGITS; i++)
        app.dig[i] = ui_image_new(app.root, 0, 0, DIGIT_W, DIGIT_H, -1, DIGIT_W, DIGIT_H);
    for (int i = 0; i < 4; i++)
        app.line[i] = ui_label_new(app.root, 0, 0, 1, 0, "");
    app.chart = wx_chart_new(app.root, 0, 0, 1, 1);
    app.list = ui_list_new(app.root, 0, 0, w, 100, 0);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    bool ok = app.dd && app.refresh && app.big && app.icon && app.chart && app.list && app.status;
    for (int i = 0; i < 4; i++)
        ok = ok && app.line[i] != NULL && app.dig[i] != NULL;
    if (!ok)
        return false;
    if (wx_icons_upload() != 0)
        fprintf(stderr, "weather: no icons: %s\n", strerror(errno));
    ui_list_set_icon_size(app.list, 16, 16);
    static const ui_list_column cols[] = {
        { "Day", 80, UI_ALIGN_LEFT }, { "Weather", 0, UI_ALIGN_LEFT }, { "Min", 52, UI_ALIGN_RIGHT },
        { "Max", 52, UI_ALIGN_RIGHT }, { "Rain", 110, UI_ALIGN_RIGHT }, { "Rain %", 60, UI_ALIGN_RIGHT },
        { "Wind", 84, UI_ALIGN_RIGHT },
    };
    ui_list_set_columns(app.list, cols, sizeof cols / sizeof cols[0]);
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.dd, UI_CHANGED, on_pick, NULL);
    ui_on(app.refresh, UI_CLICKED, on_button, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    ui_timer(1000, true, reap, NULL);
    ui_timer(TIMER_MS, true, on_timer, NULL);
    layout(w, h);
    return true;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: weather\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "weather: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.cur = -1;
    app.fetching = -1;
    app.places_path = wx_places_path();
    if (app.places_path != NULL && wx_places_load(&app.places, app.places_path) != 0)
        fprintf(stderr, "weather: %s: %s\n", app.places_path, strerror(errno));
    app.fetch = http_fetcher_new(NULL, 1, FETCH_MAX, USER_AGENT, &app.msg_fd);
    if (app.fetch == NULL) {
        fprintf(stderr, "weather: can't start the fetcher: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "weather: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(app.msg_fd, POLLIN, on_fetch, NULL);
    if (app.places.n > 0)
        app.cur = 0;
    fill_dropdown();
    send_menu();
    if (app.cur < 0)
        show_current();
    else
        select_place(0);
    if (app.places_path == NULL)
        status("No HOME: places cannot be saved");
    else if (app.places.n == 0)
        wx_settings_open(&app.places, app.places_path, true);
    ui_run();
    wx_settings_close();
    http_fetcher_free(app.fetch);
    for (int i = 0; i < WX_PLACES_MAX; i++)
        if (app.cache[i].used)
            wx_forecast_free(&app.cache[i].f);
    free(app.places_path);
    ui_exit();
    return 0;
}
