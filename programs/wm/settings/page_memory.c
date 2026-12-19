// The Memory page (task 9.28b): four stacked bars, as the card's RAM map: SRAM, PSRAM by use,
// PSRAM by process and flash. Refreshed every 2 s while the page is shown.
#include <ace/mem.h>
#include <ace/proc.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "settings_text.h"
#include "settings_widgets.h"

#define PROCS_MAX 16
#define REFRESH_MS 2000
#define GRAPHS 4

// No keys: Apply, Revert and Restore defaults are disabled here.
static sm_model model = { .ops = &settings_config_ops, .keys = NULL, .n = 0 };

static struct {
    ui_widget *graph[GRAPHS];
    int timer;                       // 0: none
    bool flash_read;                 // flash does not change: read once
    ace_mem_part_t flash[ACE_MEM_PARTS_MAX];
    int flash_n;
} w;

static size_t sum(const ace_mem_part_t *p, int n)
{
    size_t s = 0;
    for (int i = 0; i < n; i++)
        s += p[i].bytes;
    return s;
}

static void show(int g, const char *title, const ace_mem_part_t *p, int n, size_t total)
{
    int colors[ACE_MEM_PARTS_MAX];
    stx_mem_colors(p, n, colors);
    size_t scale = sum(p, n);
    sw_stackbar_set(w.graph[g], title, p, colors, n, scale > total ? scale : total);
}

static void failed(int g, const char *name)
{
    char title[80];
    snprintf(title, sizeof title, "%s: can't read (%s)", name, strerror(errno));
    sw_stackbar_set(w.graph[g], title, NULL, NULL, 0, 0);
}

// A heap's two bars (g, g + 1 is by process for PSRAM) from its parts and its heap figures.
static void heap_graph(int g, int memory, const char *name, const ace_heap_info_t *h,
                       ace_mem_part_t *parts, int *count)
{
    int n = ace_mem_parts(memory, parts, ACE_MEM_PARTS_MAX);
    *count = n;
    if (n < 0) {
        failed(g, name);
        return;
    }
    char title[80];
    stx_mem_title(name, sum(parts, n), h, title, sizeof title);
    show(g, title, parts, n, h->total);
}

static void refresh(void)
{
    ace_mem_info_t info;
    ace_mem_part_t sram[ACE_MEM_PARTS_MAX], psram[ACE_MEM_PARTS_MAX];
    int ns, np;
    if (ace_mem_info(&info) < 0) {
        failed(0, "SRAM");
        failed(1, "PSRAM");
        failed(2, "PSRAM by process");
        ns = np = -1;
    } else {
        heap_graph(0, ACE_MEM_SRAM, "SRAM", &info.internal, sram, &ns);
        heap_graph(1, ACE_MEM_PSRAM, "PSRAM", &info.psram, psram, &np);
    }

    if (np >= 0) {
        ace_proc_info_t procs[PROCS_MAX];
        int n = ace_proc_list(procs, PROCS_MAX);
        if (n < 0) {
            failed(2, "PSRAM by process");
        } else {
            ace_mem_part_t by[ACE_MEM_PARTS_MAX];
            int nb = stx_mem_by_process(procs, n, psram, np, by, ACE_MEM_PARTS_MAX);
            int running = 0;
            for (int i = 0; i < n; i++)
                running += procs[i].state == ACE_PROC_RUNNING;
            char title[80];
            snprintf(title, sizeof title, "PSRAM by process: %d process%s", running,
                     running == 1 ? "" : "es");
            show(2, title, by, nb, sum(psram, np));
        }
    }

    if (!w.flash_read) {
        w.flash_n = ace_mem_parts(ACE_MEM_FLASH, w.flash, ACE_MEM_PARTS_MAX);
        w.flash_read = w.flash_n >= 0;
    }
    if (w.flash_n < 0) {
        failed(3, "Flash");
    } else {
        char kb[16], title[80];
        stx_mem_kb(sum(w.flash, w.flash_n), kb, sizeof kb);
        snprintf(title, sizeof title, "Flash %s", kb);
        show(3, title, w.flash, w.flash_n, 0);
    }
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

static bool build(ui_widget *box, int width, int height)
{
    int pitch = height / GRAPHS;
    for (int i = 0; i < GRAPHS; i++) {
        w.graph[i] = sw_stackbar_new(box, 0, i * pitch, width, pitch - 2);
        if (w.graph[i] == NULL)
            return false;
    }
    return true;
}

settings_page page_memory = {
    .name = "Memory", .model = &model, .build = build, .load = load, .shown = shown,
    .hidden = hidden,
};
