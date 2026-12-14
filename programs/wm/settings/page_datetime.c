// The Date & time page (task 9.4f-b): set the clock by hand, the UTC offset,
// NTP, and the format of the menu bar's clock.
#include <ace/ntp.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "settings.h"
#include "settings_text.h"
#include "settings_widgets.h"

enum { K_OFFSET, K_NTP_ON, K_SERVER, K_FORMAT, K_COUNT };
static sm_key keys[K_COUNT] = {
    { .section = "clock", .key = "utc_offset" },
    { .section = "ntp", .key = "enabled" },
    { .section = "ntp", .key = "server" },
    { .section = "wm", .key = "clock_format" },
};
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = K_COUNT };

#define STATUS_MS 1000
#define OFFSET_NOT_SET "Not set"
#define BASE_ITEMS (1 + stx_offset_count)   // "Not set" and the list; an extra item follows

static struct {
    ui_widget *date, *time, *set_clock, *note;
    ui_widget *offset;
    ui_widget *ntp_on, *server, *sync, *state, *error;
    ui_widget *radio24, *radio12, *custom;
    char custom_format[SM_VALUE_MAX];
    int timer;
} w;

// ---- The widgets from the model ----------------------------------------------------------------

static bool ntp_on(void)
{
    const char *v = sm_get(&model, K_NTP_ON);
    return v == NULL || strcmp(v, "no") != 0;
}

static void load_offset(void)
{
    while (ui_list_count(w.offset) > BASE_ITEMS)
        ui_list_remove(w.offset, ui_list_count(w.offset) - 1);
    const char *v = sm_get(&model, K_OFFSET);
    if (v == NULL) {
        ui_list_select(w.offset, 0, true);
        return;
    }
    int minutes;
    int idx = stx_offset_parse(v, &minutes) ? stx_offset_index(minutes) : -1;
    if (idx >= 0) {
        ui_list_select(w.offset, 1 + idx, true);
        return;
    }
    ui_list_add(w.offset, v, 0);   // not in the list: an item holding it
    ui_list_select(w.offset, BASE_ITEMS, true);
}

static void load_format(void)
{
    const char *v = sm_get(&model, K_FORMAT);
    if (v == NULL)
        v = STX_CLOCK_24_FORMAT;
    stx_clock_kind kind = stx_clock_kind_of(v);
    if (kind == STX_CLOCK_CUSTOM)
        snprintf(w.custom_format, sizeof w.custom_format, "%s", v);
    if (w.custom_format[0] != '\0') {
        char t[64];
        snprintf(t, sizeof t, "Custom (%.40s)", w.custom_format);
        ui_widget_set_text(w.custom, t);
    }
    ui_widget_show(w.custom, w.custom_format[0] != '\0');
    ui_radio_set(kind == STX_CLOCK_24 ? w.radio24 : kind == STX_CLOCK_12 ? w.radio12 : w.custom);
}

static void update_note(void)
{
    ui_widget_set_text(w.note, ntp_on() ? "NTP will correct it later" : "");
}

static void load(void)
{
    load_offset();
    ui_check_set(w.ntp_on, ntp_on());
    const char *s = sm_get(&model, K_SERVER);
    ui_widget_set_text(w.server, s != NULL ? s : "");
    load_format();
    update_note();
}

// The clock's fields hold the current local time (the system clock is local time).
static void fill_clock(void)
{
    time_t now = time(NULL);
    struct tm tm;
    char d[16], t[16];
    if (gmtime_r(&now, &tm) == NULL)
        return;
    strftime(d, sizeof d, "%Y-%m-%d", &tm);
    strftime(t, sizeof t, "%H:%M:%S", &tm);
    ui_widget_set_text(w.date, d);
    ui_widget_set_text(w.time, t);
}

// ---- NTP status ---------------------------------------------------------------------------------

static void set_label(ui_widget *l, const char *text)
{
    const char *old = ui_widget_text(l);
    if (old == NULL || strcmp(old, text) != 0)
        ui_widget_set_text(l, text);
}

static void status_tick(int id, void *user)
{
    (void)id; (void)user;
    ace_ntp_status_t st;
    char line[96], err[140] = "";
    if (ace_ntp_status(&st) < 0) {
        snprintf(line, sizeof line, "NTP: %s", errno == ENODEV ? "no network on this board" : strerror(errno));
    } else {
        stx_ntp_text(&st, line, sizeof line);
        if (st.last_error[0] != '\0')
            snprintf(err, sizeof err, "Error: %.120s", st.last_error);
    }
    set_label(w.state, line);
    set_label(w.error, err);
}

static void shown(void)
{
    fill_clock();
    status_tick(0, NULL);
    if (w.timer < 0)
        w.timer = ui_timer(STATUS_MS, true, status_tick, NULL);
}

static void hidden(void)
{
    if (w.timer >= 0) {
        ui_timer_cancel(w.timer);
        w.timer = -1;
    }
}

// ---- Callbacks ------------------------------------------------------------------------------------

static void on_set_clock(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    int y, mo, d, h, mi, s;
    if (!stx_parse_date(ui_widget_text(w.date), &y, &mo, &d)) {
        settings_say("The date must be YYYY-MM-DD, from 2000 to 2099.", UI_MB_WARNING);
        return;
    }
    if (!stx_parse_time(ui_widget_text(w.time), &h, &mi, &s)) {
        settings_say("The time must be HH:MM:SS.", UI_MB_WARNING);
        return;
    }
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h,
                     .tm_min = mi, .tm_sec = s };
    struct timespec ts = { .tv_sec = mktime(&tm), .tv_nsec = 0 };   // no time zone: the clock is local time
    if (clock_settime(CLOCK_REALTIME, &ts) < 0) {
        char text[96];
        snprintf(text, sizeof text, "Can't set the clock: %s", strerror(errno));
        settings_say(text, UI_MB_ERROR);
        return;
    }
    shown();
}

static void on_offset(ui_widget *dd, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(dd);
    sm_set(&model, K_OFFSET, sel <= 0 ? NULL : ui_list_text(dd, sel));
    settings_edited();
}

static void on_ntp_on(ui_widget *c, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    sm_set(&model, K_NTP_ON, ui_check_get(c) ? "yes" : "no");
    update_note();
    settings_edited();
}

static void on_server(ui_widget *f, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    sm_set(&model, K_SERVER, ui_widget_text(f));
    settings_edited();
}

static void on_format(ui_widget *r, int event, void *arg, void *user)
{
    (void)r; (void)event; (void)arg;
    const char *const formats[] = { STX_CLOCK_24_FORMAT, STX_CLOCK_12_FORMAT, w.custom_format };
    sm_set(&model, K_FORMAT, formats[(intptr_t)user]);
    settings_edited();
}

static void on_sync(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    if (ace_ntp_sync() < 0) {
        char text[96];
        snprintf(text, sizeof text, "Can't sync: %s", errno == ENODEV ? "no network on this board"
                                                                       : strerror(errno));
        settings_say(text, UI_MB_ERROR);
    }
    status_tick(0, NULL);
}

// ---- Apply ------------------------------------------------------------------------------------------

static const char *check(void)
{
    if (!stx_server_ok(ui_widget_text(w.server)))
        return "The NTP server must be a name with no spaces, up to 63 characters.";
    return NULL;
}

// The system clock holds local time: a new offset moves it by the difference.
static void shift_clock(void)
{
    const sm_key *k = &keys[K_OFFSET];
    int from, to;
    if (!k->written || !k->prev_set || !k->loaded_set || !stx_offset_parse(k->prev, &from)
        || !stx_offset_parse(k->loaded, &to))
        return;                                   // from or to "Not set": the local time is unknown
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) < 0) {
        settings_say("Applied, but the clock could not be shifted.", UI_MB_WARNING);
        return;
    }
    ts.tv_sec += stx_offset_shift(from, to);
    if (clock_settime(CLOCK_REALTIME, &ts) < 0) {
        char text[96];
        snprintf(text, sizeof text, "Applied, but the clock could not be shifted: %s", strerror(errno));
        settings_say(text, UI_MB_WARNING);
    }
}

static void applied(void)
{
    shift_clock();
    if (ntp_on() && (keys[K_OFFSET].written || keys[K_NTP_ON].written || keys[K_SERVER].written)
        && ace_ntp_sync() < 0 && errno != ENODEV)
        fprintf(stderr, "settings: ace_ntp_sync: %s\n", strerror(errno));
    settings_theme_reload();   // the bar clock's format
    fill_clock();
    status_tick(0, NULL);
}

// ---- Build ---------------------------------------------------------------------------------------------

static bool build(ui_widget *box, int width, int height)
{
    (void)height;
    w.timer = -1;
    ui_widget *clock = ui_group_new(box, 0, 0, width, 72, "Set the clock");
    ui_widget *ntp = ui_group_new(box, 0, 104, width, 112, "Network time");
    ui_widget *bar = ui_group_new(box, 0, 220, width, 44, "Menu bar clock");
    if (clock == NULL || ntp == NULL || bar == NULL)
        return false;
    ui_label_new(clock, 8, 22, 48, 16, "Date:");
    w.date = ui_field_new(clock, 56, 18, 96, 0);
    ui_label_new(clock, 164, 22, 48, 16, "Time:");
    w.time = ui_field_new(clock, 212, 18, 80, 0);
    w.set_clock = ui_button_new(clock, 8, 44, 96, 22, "Set clock");
    w.note = ui_label_new(clock, 112, 48, width - 120, 16, "");
    ui_label_new(box, 0, 83, 88, 16, "UTC offset:");
    w.offset = ui_dropdown_new(box, 92, 80, 96, 0);
    w.ntp_on = ui_check_new(ntp, 8, 18, 150, 20, "Use NTP");
    ui_label_new(ntp, 8, 46, 56, 16, "Server:");
    w.server = ui_field_new(ntp, 68, 42, 220, 0);
    w.sync = ui_button_new(ntp, 8, 70, 96, 22, "Sync now");
    w.state = ui_label_new(ntp, 112, 74, width - 120, 16, "");
    w.error = ui_label_new(ntp, 8, 94, width - 16, 16, "");
    w.radio24 = ui_radio_new(bar, 8, 18, 100, 20, "24-hour");
    w.radio12 = ui_radio_new(bar, 112, 18, 100, 20, "12-hour");
    w.custom = ui_radio_new(bar, 216, 18, width - 224, 20, "Custom");
    if (w.date == NULL || w.time == NULL || w.set_clock == NULL || w.note == NULL || w.offset == NULL
        || w.ntp_on == NULL || w.server == NULL || w.sync == NULL || w.state == NULL || w.error == NULL
        || w.radio24 == NULL || w.radio12 == NULL || w.custom == NULL)
        return false;
    ui_field_set_max_length(w.date, 12);
    ui_field_set_max_length(w.time, 12);
    ui_field_set_max_length(w.server, ACE_NTP_SERVER_MAX);
    ui_dropdown_set_rows(w.offset, 8);
    ui_list_add(w.offset, OFFSET_NOT_SET, 0);
    for (int i = 0; i < stx_offset_count; i++) {
        char t[8];
        stx_offset_format(stx_offsets[i], t, sizeof t);
        ui_list_add(w.offset, t, stx_offsets[i]);
    }
    ui_on(w.set_clock, UI_CLICKED, on_set_clock, NULL);
    ui_on(w.offset, UI_CHANGED, on_offset, NULL);
    ui_on(w.ntp_on, UI_CHANGED, on_ntp_on, NULL);
    ui_on(w.server, UI_CHANGED, on_server, NULL);
    ui_on(w.sync, UI_CLICKED, on_sync, NULL);
    ui_on(w.radio24, UI_CHANGED, on_format, (void *)(intptr_t)0);
    ui_on(w.radio12, UI_CHANGED, on_format, (void *)(intptr_t)1);
    ui_on(w.custom, UI_CHANGED, on_format, (void *)(intptr_t)2);
    return true;
}

settings_page page_datetime = {
    .name = "Date & time", .model = &model, .build = build, .load = load, .check = check,
    .applied = applied, .shown = shown, .hidden = hidden,
};
