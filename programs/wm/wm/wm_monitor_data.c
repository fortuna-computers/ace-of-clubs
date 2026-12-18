// The system monitor panel's rules (wm_monitor_data.h).
#include "wm_monitor_data.h"

#include <stdio.h>

#define PANEL_W 128
#define RIGHT_GAP 8
#define TOP_GAP 8
#define MARGIN 4
#define LINE_H 9                   // tiny5 (slot 4) cell height
#define CHART_W MON_HIST
#define CHART_H 24
#define GAP 6                      // between sections
#define BAR_H 6

void mon_hist_push(mon_hist *h, int percent)
{
    h->v[h->next] = (uint8_t)(percent < 0 ? 0 : percent > 100 ? 100 : percent);
    h->next = (h->next + 1) % MON_HIST;
    if (h->count < MON_HIST)
        h->count++;
}

int mon_hist_at(const mon_hist *h, int col)
{
    if (col < 0 || col >= MON_HIST)
        return 0;
    int age = MON_HIST - 1 - col;      // 0: newest
    if (age >= h->count)
        return 0;
    return h->v[(h->next - 1 - age + 2 * MON_HIST) % MON_HIST];
}

int mon_cpu_percent(const ace_cpu_times_t *before, const ace_cpu_times_t *now)
{
    uint64_t busy = 0, total = 0;
    for (int i = 0; i < ACE_CPU_CORES; i++) {
        if (now->busy_us[i] > before->busy_us[i])
            busy += now->busy_us[i] - before->busy_us[i];
        if (now->total_us[i] > before->total_us[i])
            total += now->total_us[i] - before->total_us[i];
    }
    if (total == 0)
        return 0;
    return busy >= total ? 100 : (int)(busy * 100 / total);
}

int mon_percent(uint64_t used, uint64_t size)
{
    if (size == 0)
        return 0;
    return used >= size ? 100 : (int)(used * 100 / size);
}

int mon_heap_percent(size_t total, size_t free)
{
    if (total == 0 || free > total)
        return 0;
    return mon_percent(total - free, total);
}

void mon_size_text(uint64_t bytes, char *buf, size_t size)
{
    static const struct { uint64_t unit; char letter; } units[] = {
        { 1ULL << 30, 'G' }, { 1ULL << 20, 'M' },
    };
    for (size_t i = 0; i < sizeof units / sizeof units[0]; i++) {
        if (bytes < units[i].unit)
            continue;
        uint64_t tenths = (bytes * 10 + units[i].unit / 2) / units[i].unit;
        if (tenths < 100)
            snprintf(buf, size, "%u.%u%c", (unsigned)(tenths / 10), (unsigned)(tenths % 10),
                     units[i].letter);
        else
            snprintf(buf, size, "%u%c", (unsigned)(tenths / 10), units[i].letter);
        return;
    }
    snprintf(buf, size, "%uK", (unsigned)(bytes / 1024));
}

void mon_cpu_label(int percent, char *buf, size_t size)
{
    snprintf(buf, size, "CPU %d%%", percent);
}

void mon_mem_label(const char *name, int percent, uint64_t free_bytes, char *buf, size_t size)
{
    char f[16];
    mon_size_text(free_bytes, f, sizeof f);
    snprintf(buf, size, "%s %d%% %s free", name, percent, f);
}

void mon_temp_label(bool ok, int tenths, char *buf, size_t size)
{
    if (!ok) {
        snprintf(buf, size, "Temp -");
        return;
    }
    unsigned a = (unsigned)(tenths < 0 ? -tenths : tenths);
    snprintf(buf, size, "Temp %s%u.%u C", tenths < 0 ? "-" : "", a / 10, a % 10);
}

void mon_tmp_label(uint64_t size, uint64_t free_bytes, char *buf, size_t size_buf)
{
    if (size == 0) {
        buf[0] = '\0';
        return;
    }
    char u[16], s[16];
    mon_size_text(free_bytes > size ? 0 : size - free_bytes, u, sizeof u);
    mon_size_text(size, s, sizeof s);
    snprintf(buf, size_buf, "Tmp %s / %s", u, s);
}

void mon_sd_label(uint64_t size, uint64_t free_bytes, char *buf, size_t size_buf)
{
    if (size == 0) {
        snprintf(buf, size_buf, "No SD card");
        return;
    }
    char u[16], s[16];
    mon_size_text(free_bytes > size ? 0 : size - free_bytes, u, sizeof u);
    mon_size_text(size, s, sizeof s);
    snprintf(buf, size_buf, "SD %s / %s", u, s);
}

void mon_layout_make(int screen_w, int bar_h, mon_layout *o)
{
    int x = screen_w - RIGHT_GAP - PANEL_W, y = bar_h + TOP_GAP;
    int ix = x + MARGIN, iw = PANEL_W - 2 * MARGIN;
    int cy = y + MARGIN;
    for (int i = 0; i < MON_CHARTS; i++) {
        o->label[i] = (mon_rect){ ix, cy, iw, LINE_H };
        o->chart[i] = (mon_rect){ ix, cy + LINE_H, CHART_W, CHART_H };
        cy += LINE_H + CHART_H + GAP;
        if (i == MON_CPU) {
            o->ram = (mon_rect){ ix, cy, iw, LINE_H };
            cy += LINE_H + GAP;
        }
    }
    o->temp = (mon_rect){ ix, cy, iw, LINE_H };
    o->up = (mon_rect){ ix, cy + LINE_H, iw, LINE_H };
    cy += 2 * LINE_H + GAP;
    o->host = (mon_rect){ ix, cy, iw, LINE_H };
    o->ip = (mon_rect){ ix, cy + LINE_H, iw, LINE_H };
    o->pub = (mon_rect){ ix, cy + 2 * LINE_H, iw, LINE_H };
    cy += 3 * LINE_H + GAP;
    o->sd_label = (mon_rect){ ix, cy, iw, LINE_H };
    o->sd_bar = (mon_rect){ ix, cy + LINE_H, iw, BAR_H };
    cy += LINE_H + BAR_H;
    o->tmp = (mon_rect){ ix, cy, iw, LINE_H };
    cy += LINE_H + MARGIN;
    o->panel = (mon_rect){ x, y, PANEL_W, cy - y };
}
