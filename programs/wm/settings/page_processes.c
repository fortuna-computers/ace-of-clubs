// The Processes page (task 9.4g2): the system's memory and the process list,
// refreshed every 2 s while the page is shown, and a Kill button.
#include <ace/mem.h>
#include <ace/proc.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "settings.h"
#include "settings_text.h"

#define PROCS_MAX 16
#define REFRESH_MS 2000
#define BAR_RANGE 1000

// No keys: Apply, Revert and Restore defaults are disabled here.
static sm_model model = { .ops = &settings_config_ops, .keys = NULL, .n = 0 };

static struct {
    ui_widget *bar[2], *text[2], *header, *list, *kill;
    int timer;                       // 0: none
    ace_proc_info_t procs[PROCS_MAX];
    int count;
} w;

static int by_pid(const void *a, const void *b)
{
    return ((const ace_proc_info_t *)a)->pid - ((const ace_proc_info_t *)b)->pid;
}

static const ace_proc_info_t *find(int pid)
{
    for (int i = 0; i < w.count; i++)
        if (w.procs[i].pid == pid)
            return &w.procs[i];
    return NULL;
}

static const ace_proc_info_t *selected(void)
{
    int row = ui_list_selected(w.list);
    return row < 0 ? NULL : find((int)ui_list_data(w.list, row));
}

static void update_kill(void)
{
    const ace_proc_info_t *p = selected();
    ui_widget_enable(w.kill, p != NULL && stx_proc_killable(p));
}

static void show_heap(int i, const ace_heap_info_t *h)
{
    char text[96];
    if (h == NULL) {
        ui_progress_set(w.bar[i], 0);
        ui_widget_set_text(w.text[i], "Unknown");
        return;
    }
    ui_progress_set(w.bar[i], h->total == 0 ? 0 : (int)((h->total - h->free) * BAR_RANGE / h->total));
    stx_heap_text(h, text, sizeof text);
    ui_widget_set_text(w.text[i], text);
}

static void refresh(void)
{
    ace_mem_info_t mem;
    bool have = ace_mem_info(&mem) == 0;
    show_heap(0, have ? &mem.internal : NULL);
    show_heap(1, have ? &mem.psram : NULL);

    int keep = -1;   // the selected row's pid
    const ace_proc_info_t *old = selected();
    if (old != NULL)
        keep = old->pid;

    int n = ace_proc_list(w.procs, PROCS_MAX);
    w.count = n < 0 ? 0 : n;
    qsort(w.procs, w.count, sizeof w.procs[0], by_pid);

    ui_list_clear(w.list);
    for (int i = 0; i < w.count; i++) {
        char row[64];
        stx_proc_row(&w.procs[i], row, sizeof row);
        ui_list_add(w.list, row, w.procs[i].pid);
        if (w.procs[i].pid == keep) {
            ui_list_select(w.list, i, true);
            ui_list_show(w.list, i);
        }
    }
    update_kill();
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
    update_kill();
}

static void on_kill(ui_widget *b, int event, void *arg, void *user)
{
    (void)b; (void)event; (void)arg; (void)user;
    const ace_proc_info_t *p = selected();
    if (p == NULL || !stx_proc_killable(p)) {
        refresh();
        return;
    }
    ace_proc_info_t target = *p;   // refresh() rewrites the list under us
    char text[160];
    stx_kill_question(&target, getpid(), text, sizeof text);
    if (ui_message_box_run(settings_window(), "Settings", text,
                           UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2) != UI_ID_YES)
        return;
    if (kill(target.pid, SIGKILL) < 0) {
        snprintf(text, sizeof text, "Can't end process %d (%s): %s", target.pid, target.name,
                 strerror(errno));
        settings_say(text, UI_MB_ERROR);
    }
    refresh();
}

static bool build(ui_widget *box, int width, int height)
{
    ui_widget *group = ui_group_new(box, 0, 0, width, 84, "Memory");
    if (group == NULL)
        return false;
    static const char *const names[2] = { "Internal RAM", "PSRAM" };
    for (int i = 0; i < 2; i++) {
        int y = 16 + i * 32;
        ui_label_new(group, 8, y + 2, 96, 16, names[i]);
        w.bar[i] = ui_progress_new(group, 104, y, width - 112, 14);
        w.text[i] = ui_label_new(group, 104, y + 14, width - 112, 16, "");
        if (w.bar[i] == NULL || w.text[i] == NULL)
            return false;
        ui_progress_set_range(w.bar[i], 0, BAR_RANGE);
        ui_progress_set_text(w.bar[i], false);
    }
    char header[64];
    stx_proc_header(header, sizeof header);
    w.header = ui_label_new(box, 4, 92, width - 4, 16, header);
    w.list = ui_list_new(box, 0, 110, width, height - 110 - 32, 0);
    w.kill = ui_button_new(box, 0, height - 24, 100, 24, "Kill");
    if (w.header == NULL || w.list == NULL || w.kill == NULL)
        return false;
    ui_on(w.list, UI_CHANGED, on_list, NULL);
    ui_on(w.kill, UI_CLICKED, on_kill, NULL);
    return true;
}

settings_page page_processes = {
    .name = "Processes", .model = &model, .build = build, .load = load, .shown = shown,
    .hidden = hidden,
};
