// weather_settings: see the header. Geocoding has its own http_fetcher (one at a time, 64 KB) so
// a forecast refresh never clears a search and the other way round.
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "http_fetch.h"
#include "ui.h"
#include "weather_api.h"
#include "weather_settings.h"

#define GEO_URL "https://geocoding-api.open-meteo.com"
#define USER_AGENT "ace-weather/1"
#define GEO_MAX (64 * 1024)
#define RESULTS_MAX 10
#define WIN_W 420
#define WIN_H 340

static struct {
    ui_window *win;
    ui_widget *root, *places, *remove, *home, *field, *search, *results, *add, *status, *metric, *imperial;
    wx_places *pl;
    const char *path;
    http_fetcher *fetch;
    int msg_fd, watch_id;
    int seq;
    bool searching;
    wx_place found[RESULTS_MAX];
    int n_found;
    char query[96];
} s;

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(s.status, text);
}

static void update_buttons(void)
{
    bool have = ui_list_selected(s.places) >= 0;
    ui_widget_enable(s.remove, have);
    ui_widget_enable(s.home, have && ui_list_selected(s.places) > 0);
    ui_widget_enable(s.add, ui_list_selected(s.results) >= 0);
}

static void fill_places(int select)
{
    ui_list_clear(s.places);
    for (int i = 0; i < s.pl->n; i++) {
        char name[WX_NAME_MAX + 8];
        snprintf(name, sizeof name, "%s%s", s.pl->v[i].name, i == 0 ? " (home)" : "");
        ui_list_add(s.places, name, i);
    }
    if (select >= 0 && select < s.pl->n)
        ui_list_select(s.places, select, true);
    update_buttons();
}

// Every change is saved at once; a failed save keeps the change in memory and says so.
static void changed(int select, const char *ok_message)
{
    fill_places(select);
    if (s.path == NULL)
        status("No HOME: places cannot be saved");
    else if (wx_places_save(s.pl, s.path) != 0)
        status("Could not save %s: %s", s.path, strerror(errno));
    else if (ok_message != NULL)
        status("%s", ok_message);
    weather_places_changed();
}

// ---- Places -------------------------------------------------------------------------------------

static void on_remove(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int i = ui_list_selected(s.places);
    if (i < 0 || wx_places_remove(s.pl, i) != 0)
        return;
    changed(i < s.pl->n ? i : s.pl->n - 1, "Removed");    // removing home makes the next one home
}

static void on_home(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int i = ui_list_selected(s.places);
    if (i < 0 || wx_places_set_home(s.pl, i) != 0)
        return;
    changed(0, "Home set");
}

static void on_place_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    update_buttons();
}

// ---- Search -------------------------------------------------------------------------------------

static void start_search(void)
{
    const char *q = ui_widget_text(s.field);
    while (*q == ' ')
        q++;
    if (*q == '\0')
        return;
    snprintf(s.query, sizeof s.query, "%s", q);
    const char *base = getenv("WEATHER_GEO_URL");
    char *url = wx_url_geocode(base != NULL && base[0] != '\0' ? base : GEO_URL, s.query);
    if (url == NULL) {
        status("Can't build the URL: %s", strerror(errno));
        return;
    }
    http_fetch_clear(s.fetch);                      // a new search replaces the one running
    s.seq++;
    if (http_fetch_add(s.fetch, url, s.seq) != 0) {
        status("Can't search: %s", strerror(errno));
        free(url);
        return;
    }
    free(url);
    s.searching = true;
    ui_list_clear(s.results);
    s.n_found = 0;
    update_buttons();
    status("Searching...");
}

static void on_search(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    start_search();
}

static void got_answer(const http_fetch_result *r)
{
    s.searching = false;
    char err[WX_ERR_MAX + 32] = "";
    int n = 0;
    if (r->status == 0)
        snprintf(err, sizeof err, "%s", r->err);
    else if (r->body == NULL || r->len == 0)
        snprintf(err, sizeof err, "HTTP %d: empty answer", r->status);
    else if ((n = wx_parse_geocode(r->body, r->len, s.found, RESULTS_MAX, err, sizeof err)) < 0 && r->status != 200)
        snprintf(err + strlen(err), sizeof err - strlen(err), " (HTTP %d)", r->status);
    else if (n >= 0 && r->status != 200)
        snprintf(err, sizeof err, "HTTP %d", r->status);
    fprintf(stderr, "weather: GET /v1/search: %d, %zu bytes\n", r->status, r->len);
    if (err[0] != '\0' || n < 0) {
        fprintf(stderr, "weather: /v1/search: %s\n", err);
        status("Search failed: %s", err);
        return;
    }
    s.n_found = n;
    for (int i = 0; i < n; i++)
        ui_list_add(s.results, s.found[i].name, i);
    if (n == 0)
        status("No place called %s", s.query);
    else
        status("%d found: pick one and Add", n);
    if (n > 0)
        ui_list_select(s.results, 0, true);
    update_buttons();
}

static void on_fetch(int fd, short revents, void *user)
{
    (void)fd; (void)revents; (void)user;
    http_fetch_result r;
    while (http_fetch_next(s.fetch, &r)) {
        if (r.tag == s.seq)
            got_answer(&r);
        free(r.body);
    }
}

static void on_add(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int i = ui_list_selected(s.results);
    if (i < 0 || i >= s.n_found)
        return;
    if (wx_places_add(s.pl, &s.found[i]) != 0) {
        if (errno == EEXIST)
            status("Already in the list");
        else if (errno == ENOSPC)
            status("%d places at most", WX_PLACES_MAX);
        else
            status("Can't add: %s", strerror(errno));
        return;
    }
    changed(s.pl->n - 1, "Added");
}

static void on_result_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    update_buttons();
}

// ---- Units --------------------------------------------------------------------------------------

static void on_units(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    const char *v = w == s.imperial ? "imperial" : "metric";
    if (ace_config_set("weather", "units", v) != 0) {
        status("Could not set weather.units: %s", strerror(errno));
        return;
    }
    status("Units: %s", v);
    weather_units_changed();
}

// ---- The window ---------------------------------------------------------------------------------

static void layout(int w, int h)
{
    const int m = 8, bw = 96, bh = 24;
    int y = m;
    ui_widget_move(s.root, 0, 0, w, h);
    ui_widget_move(s.places, m, y + 14, w - bw - 3 * m, 100);
    ui_widget_move(s.remove, w - bw - m, y + 14, bw, bh);
    ui_widget_move(s.home, w - bw - m, y + 14 + bh + 4, bw, bh);
    y += 14 + 100 + 10;
    ui_widget_move(s.field, m, y + 14, w - bw - 3 * m, bh);
    ui_widget_move(s.search, w - bw - m, y + 14, bw, bh);
    y += 14 + bh + 4;
    ui_widget_move(s.results, m, y, w - bw - 3 * m, 100);
    ui_widget_move(s.add, w - bw - m, y, bw, bh);
    y += 100 + 8;
    ui_widget_move(s.metric, m, y, 180, 20);
    ui_widget_move(s.imperial, m + 190, y, 200, 20);
    y += 24;
    ui_widget_move(s.status, m, h - 22, w - 2 * m, 18);
    (void)y;
}

static void destroy_fetch(void)
{
    if (s.watch_id >= 0)
        ui_unwatch_fd(s.watch_id);
    s.watch_id = -1;
    http_fetcher_free(s.fetch);
    s.fetch = NULL;
}

void wx_settings_close(void)
{
    if (s.win == NULL)
        return;
    destroy_fetch();
    ui_window *w = s.win;
    memset(&s, 0, sizeof s);
    s.watch_id = -1;
    ui_widget_destroy(w);
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    wx_settings_close();
}

static ui_widget *label(const char *text, int x, int y)
{
    return ui_label_new(s.root, x, y, 0, 0, text);
}

void wx_settings_open(wx_places *places, const char *path, bool focus_search)
{
    if (s.win != NULL) {
        ui_widget_focus(focus_search ? s.field : s.places);
        return;
    }
    memset(&s, 0, sizeof s);
    s.watch_id = -1;
    s.pl = places;
    s.path = path;
    s.fetch = http_fetcher_new(NULL, 1, GEO_MAX, USER_AGENT, &s.msg_fd);
    s.win = s.fetch != NULL ? ui_window_new("Weather settings", WIN_W, WIN_H, 0) : NULL;
    s.root = s.win != NULL ? ui_widget_new(s.win, ui_default_proc, 0, 0, WIN_W, WIN_H, 0) : NULL;
    if (s.root == NULL) {
        fprintf(stderr, "weather: can't open the settings window: %s\n", strerror(errno));
        destroy_fetch();
        if (s.win != NULL)
            ui_widget_destroy(s.win);
        memset(&s, 0, sizeof s);
        s.watch_id = -1;
        return;
    }
    label("Places", 8, 8);
    s.places = ui_list_new(s.root, 0, 0, 1, 1, 0);
    s.remove = ui_button_new(s.root, 0, 0, 1, 1, "Remove");
    s.home = ui_button_new(s.root, 0, 0, 1, 1, "Set as home");
    label("Add a place", 8, 8 + 14 + 100 + 10);
    s.field = ui_field_new(s.root, 0, 0, 1, 1);
    s.search = ui_button_new(s.root, 0, 0, 1, 1, "Search");
    s.results = ui_list_new(s.root, 0, 0, 1, 1, 0);
    s.add = ui_button_new(s.root, 0, 0, 1, 1, "Add");
    s.metric = ui_radio_new(s.root, 0, 0, 1, 1, "Metric (\xc2\xb0""C, km/h, mm)");
    s.imperial = ui_radio_new(s.root, 0, 0, 1, 1, "Imperial (\xc2\xb0""F, mph, in)");
    s.status = ui_label_new(s.root, 0, 0, 1, 1, "");
    if (!(s.places && s.remove && s.home && s.field && s.search && s.results && s.add && s.metric &&
          s.imperial && s.status)) {
        fprintf(stderr, "weather: can't build the settings window: %s\n", strerror(errno));
        wx_settings_close();
        return;
    }
    char v[16];
    ace_config_get("weather", "units", "metric", v, sizeof v);
    ui_radio_set(wx_units_parse(v) == WX_IMPERIAL ? s.imperial : s.metric);
    ui_on(s.remove, UI_CLICKED, on_remove, NULL);
    ui_on(s.home, UI_CLICKED, on_home, NULL);
    ui_on(s.places, UI_CHANGED, on_place_pick, NULL);
    ui_on(s.search, UI_CLICKED, on_search, NULL);
    ui_on(s.field, UI_ACTIVATE, on_search, NULL);        // Enter searches
    ui_on(s.add, UI_CLICKED, on_add, NULL);
    ui_on(s.results, UI_ACTIVATE, on_add, NULL);         // a double-click adds
    ui_on(s.results, UI_CHANGED, on_result_pick, NULL);
    ui_on(s.metric, UI_CHANGED, on_units, NULL);
    ui_on(s.imperial, UI_CHANGED, on_units, NULL);
    ui_on(s.win, UI_CLOSE, on_close, NULL);
    s.watch_id = ui_watch_fd(s.msg_fd, POLLIN, on_fetch, NULL);
    layout(WIN_W, WIN_H);
    fill_places(s.pl->n > 0 ? 0 : -1);
    ui_widget_focus(focus_search || s.pl->n == 0 ? s.field : s.places);
}
