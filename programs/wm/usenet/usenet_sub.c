// usenet_sub: see usenet_sub.h.
#include "usenet_sub.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DLG_W 460
#define DLG_H 330

#define MAX_SHOWN 500

static struct {
    ui_window *dlg;
    ui_widget *pattern, *search, *list, *toggle, *status;
    newsrc_t *nr;
    bool searching, changed;
    char *names[MAX_SHOWN];             // the groups in the list, by row
    int n;
} d;

static void free_names(void)
{
    for (int i = 0; i < d.n; i++)
        free(d.names[i]);
    d.n = 0;
}

static bool is_subscribed(const char *name)
{
    const nr_group_t *g = newsrc_find(d.nr, name);
    return g != NULL && g->subscribed;
}

static void row_text(char *out, size_t n, int i)
{
    snprintf(out, n, "%s%s", is_subscribed(d.names[i]) ? "* " : "  ", d.names[i]);
}

static void update_toggle(void)
{
    int sel = ui_list_selected(d.list);
    if (sel < 0 || sel >= d.n) {
        ui_widget_enable(d.toggle, false);
        ui_widget_set_text(d.toggle, "Subscribe");
        return;
    }
    ui_widget_enable(d.toggle, true);
    ui_widget_set_text(d.toggle, is_subscribed(d.names[sel]) ? "Unsubscribe" : "Subscribe");
}

static void on_select(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    update_toggle();
}

static void on_toggle(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(d.list);
    if (sel < 0 || sel >= d.n)
        return;
    if (is_subscribed(d.names[sel])) {
        newsrc_unsubscribe(d.nr, d.names[sel]);
    } else if (newsrc_subscribe(d.nr, d.names[sel]) == NULL) {
        ui_widget_set_text(d.status, "Out of memory.");
        return;
    }
    d.changed = true;
    char text[200];
    row_text(text, sizeof text, sel);
    ui_list_set_text(d.list, sel, text);
    update_toggle();
}

static void on_search(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (d.searching)
        return;
    net_job_t j = { .kind = NJ_LIST };
    const char *p = ui_widget_text(d.pattern);
    // The whole list is megabytes: ask for a pattern with something before its first wildcard.
    if (p[0] == '\0' || p[0] == '*' || p[0] == '?') {
        ui_widget_set_text(d.status, "Start the pattern with a name, such as comp.lang.*");
        return;
    }
    snprintf(j.pattern, sizeof j.pattern, "%s", p);
    if (net_submit(&j) < 0) {
        ui_widget_set_text(d.status, "The network thread is busy: try again in a moment.");
        return;
    }
    d.searching = true;
    ui_widget_enable(d.search, false);
    ui_widget_set_text(d.status, "Searching...");
}

void usenet_sub_list_done(const net_result_t *r)
{
    if (!d.searching || d.dlg == NULL)
        return;
    d.searching = false;
    ui_widget_enable(d.search, true);
    if (r->err != 0) {
        char text[300];
        snprintf(text, sizeof text, "Failed: %s", r->msg);
        ui_widget_set_text(d.status, text);
        return;
    }
    ui_list_clear(d.list);
    free_names();
    for (size_t i = 0; i < r->nlisted && d.n < MAX_SHOWN; i++) {
        if (strstr(r->listed[i].name, "binaries") != NULL)
            continue;
        d.names[d.n] = strdup(r->listed[i].name);
        if (d.names[d.n] == NULL)
            break;
        char text[200];
        row_text(text, sizeof text, d.n);
        ui_list_add(d.list, text, d.n);
        d.n++;
    }
    char text[120];
    if (d.n == 0)
        snprintf(text, sizeof text, "No group matches.");
    else
        snprintf(text, sizeof text, "%d group%s%s.", d.n, d.n == 1 ? "" : "s",
                 r->listed_more ? " (more match: narrow the pattern)" : "");
    ui_widget_set_text(d.status, text);
    update_toggle();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_OK);
}

bool usenet_sub_run(ui_window *owner, newsrc_t *nr)
{
    memset(&d, 0, sizeof d);
    d.nr = nr;
    d.dlg = ui_dialog_new(owner, "Subscribe", DLG_W, DLG_H, 0);
    if (d.dlg == NULL)
        return false;
    ui_label_new(d.dlg, 8, 12, 60, 16, "Groups:");
    d.pattern = ui_field_new(d.dlg, 70, 8, DLG_W - 70 - 96, 0);
    d.search = ui_button_new(d.dlg, DLG_W - 88, 7, 80, 26, "Search");
    d.list = ui_list_new(d.dlg, 8, 40, DLG_W - 16, DLG_H - 40 - 74, 0);
    d.status = ui_label_new(d.dlg, 8, DLG_H - 68, DLG_W - 16, 16,
                            "Type a pattern such as comp.lang.* and press Search.");
    d.toggle = ui_button_new(d.dlg, 8, DLG_H - 36, 110, 26, "Subscribe");
    ui_widget *close = ui_button_new(d.dlg, DLG_W - 88, DLG_H - 36, 80, 26, "Close");
    if (d.pattern == NULL || d.search == NULL || d.list == NULL || d.status == NULL || d.toggle == NULL
        || close == NULL) {
        ui_widget_destroy(d.dlg);
        memset(&d, 0, sizeof d);
        return false;
    }
    ui_field_set_max_length(d.pattern, 100);
    ui_widget_enable(d.toggle, false);
    ui_on(d.search, UI_CLICKED, on_search, NULL);
    ui_on(d.toggle, UI_CLICKED, on_toggle, NULL);
    ui_on(d.list, UI_CHANGED, on_select, NULL);
    ui_on(close, UI_CLICKED, on_close, NULL);
    ui_window_set_default(d.dlg, d.search);
    ui_window_set_cancel(d.dlg, close);
    ui_widget_focus(d.pattern);
    ui_dialog_run(d.dlg);
    bool changed = d.changed;
    free_names();
    memset(&d, 0, sizeof d);
    return changed;
}
