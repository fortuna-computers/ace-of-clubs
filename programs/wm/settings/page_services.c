// The Services page (task 9.13): the services init supervises, Start / Stop /
// Restart, and a "Start at boot" check box (init.services, saved by Apply).
// Refreshed every 2 s while the page is shown.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"
#include "settings_text.h"

#define REFRESH_MS 2000

static sm_key keys[1] = { { .section = "init", .key = "services" } };
static sm_model model = { .ops = &settings_config_ops, .keys = keys, .n = 1 };

static struct {
    ui_widget *header, *list, *status, *start, *stop, *restart, *boot;
    int timer;                       // 0: none
    service_info svc[SERVICE_MAX];
    int count;
} w;

static int by_name(const void *a, const void *b)
{
    return strcmp(((const service_info *)a)->name, ((const service_info *)b)->name);
}

static const char *pending_list(void)
{
    const char *v = sm_get(&model, 0);
    return v != NULL ? v : "";
}

static const service_info *selected(void)
{
    int row = ui_list_selected(w.list);
    return row < 0 ? NULL : &w.svc[ui_list_data(w.list, row)];
}

static void update_controls(void)
{
    const service_info *s = selected();
    bool running = s != NULL && s->state == SERVICE_RUNNING;
    ui_widget_enable(w.start, s != NULL && !running);
    ui_widget_enable(w.stop, s != NULL && (running || s->state == SERVICE_WAITING));
    ui_widget_enable(w.restart, running);
    ui_widget_enable(w.boot, s != NULL);
    ui_check_set(w.boot, s != NULL && stx_word_has(pending_list(), s->name));
}

// Rebuild the rows from w.svc (state from init, boot column from the pending value).
static void fill_rows(const char *keep)
{
    ui_list_clear(w.list);
    for (int i = 0; i < w.count; i++) {
        char row[64];
        stx_service_row(&w.svc[i], stx_word_has(pending_list(), w.svc[i].name), row, sizeof row);
        ui_list_add(w.list, row, i);
        if (keep != NULL && strcmp(keep, w.svc[i].name) == 0) {
            ui_list_select(w.list, i, true);
            ui_list_show(w.list, i);
        }
    }
    update_controls();
}

static void refresh(void)
{
    char keep[SERVICE_NAME_MAX + 1] = "";
    const service_info *old = selected();
    if (old != NULL)
        snprintf(keep, sizeof keep, "%s", old->name);

    int n = service_list(w.svc, SERVICE_MAX);
    if (n < 0) {
        char text[96];
        stx_service_error("list", "services", errno, text, sizeof text);
        ui_widget_set_text(w.status, text);
        n = 0;
    } else {
        ui_widget_set_text(w.status, "");
    }
    w.count = n;
    qsort(w.svc, w.count, sizeof w.svc[0], by_name);
    fill_rows(keep);
}

static void load(void)
{
    refresh();
}

static void on_tick(int id, void *user)
{
    (void)id; (void)user;
    refresh();
}

static void shown(void)
{
    refresh();
    if (w.timer == 0)
        w.timer = ui_timer(REFRESH_MS, true, on_tick, NULL);
}

static void hidden(void)
{
    if (w.timer != 0) {
        ui_timer_cancel(w.timer);
        w.timer = 0;
    }
}

static void on_list(ui_widget *l, int event, void *arg, void *user)
{
    (void)l; (void)event; (void)arg; (void)user;
    update_controls();
}

static void act(const char *verb, int (*call)(const char *))
{
    const service_info *s = selected();
    if (s == NULL)
        return;
    char name[SERVICE_NAME_MAX + 1];
    snprintf(name, sizeof name, "%s", s->name);   // refresh() rewrites the list
    if (call(name) < 0) {
        char text[160];
        stx_service_error(verb, name, errno, text, sizeof text);
        settings_say(text, UI_MB_ERROR);
    }
    refresh();
}

static void on_start(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    act("start", service_start);
}

static void on_stop(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    act("stop", service_stop);
}

static void on_restart(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    act("restart", service_restart);
}

static void on_boot(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    const service_info *s = selected();
    if (s == NULL)
        return;
    char name[SERVICE_NAME_MAX + 1], list[SM_VALUE_MAX];
    snprintf(name, sizeof name, "%s", s->name);
    stx_word_set(pending_list(), name, ui_check_get(w.boot), list, sizeof list);
    sm_set(&model, 0, list);
    settings_edited();
    fill_rows(name);
}

static bool build(ui_widget *box, int width, int height)
{
    char header[64];
    stx_service_header(header, sizeof header);
    w.header = ui_label_new(box, 4, 0, width - 4, 16, header);
    w.list = ui_list_new(box, 0, 18, width, height - 18 - 90, 0);
    w.status = ui_label_new(box, 0, height - 70, width, 16, "");
    w.start = ui_button_new(box, 0, height - 50, 80, 24, "Start");
    w.stop = ui_button_new(box, 88, height - 50, 80, 24, "Stop");
    w.restart = ui_button_new(box, 176, height - 50, 80, 24, "Restart");
    w.boot = ui_check_new(box, 0, height - 22, 0, 0, "Start at boot");
    if (w.header == NULL || w.list == NULL || w.status == NULL || w.start == NULL ||
        w.stop == NULL || w.restart == NULL || w.boot == NULL)
        return false;
    ui_widget *note = ui_label_new(box, 120, height - 20, width - 120, 16,
                                   "Applies at the next boot.");
    if (note == NULL)
        return false;
    ui_on(w.list, UI_CHANGED, on_list, NULL);
    ui_on(w.start, UI_CLICKED, on_start, NULL);
    ui_on(w.stop, UI_CLICKED, on_stop, NULL);
    ui_on(w.restart, UI_CLICKED, on_restart, NULL);
    ui_on(w.boot, UI_CHANGED, on_boot, NULL);
    return true;
}

settings_page page_services = {
    .name = "Services", .model = &model, .build = build, .load = load, .shown = shown,
    .hidden = hidden,
};
