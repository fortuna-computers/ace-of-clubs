// The system monitor panel on the desktop (task 9.18b): charts of CPU and PSRAM
// (RAM and the RAM drive are text only), the temperature, hostname, IP addresses and the SD card's use, drawn
// into the root window under every other window. The rules (history, percent
// math, texts, layout) are wm_monitor_data.c's; this file samples the kernel
// and talks to the card. DECISIONS "System monitor (9.18) planned" (gui.md).
#include "wm.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <ace/config.h>
#include <ace/fs.h>
#include <ace/mem.h>
#include <ace/sys.h>
#include <ace/wifi.h>

#include "wm_monitor_data.h"
#include "wm_status.h"

#define FONT_SLOT 4            // tiny5, 6x9: fixed whatever [wm] font is
#define FONT_W 6
#define TEXT_MAX 24            // a line (20 characters fit in 120 px) and its NUL
#define SAMPLE_MS 1000
#define SD_EVERY 30            // samples between two looks at the SD card

enum { L_CPU, L_RAM, L_PSRAM, L_TEMP, L_UP, L_HOST, L_IP, L_PUBLIC, L_SD, L_TMP, LINES };

static bool shown;
static mon_layout lay;
static mon_hist hist[MON_CHARTS];
static char text[LINES][TEXT_MAX];       // as drawn (and to repaint from)
static int sd_percent;
static bool sd_present;
static long next_ms;
static int sd_countdown;
static ace_cpu_times_t last_cpu;
static bool have_cpu;

static mon_rect line_rect(int i)
{
    switch (i) {
    case L_CPU: return lay.label[MON_CPU];
    case L_PSRAM: return lay.label[MON_PSRAM];
    case L_RAM: return lay.ram;
    case L_TEMP: return lay.temp;
    case L_UP: return lay.up;
    case L_HOST: return lay.host;
    case L_IP: return lay.ip;
    case L_PUBLIC: return lay.pub;
    case L_TMP: return lay.tmp;
    default: return lay.sd_label;
    }
}

static uint8_t fill_color(void)
{
    return wm_theme_now.monitor_back == WM_THEME_NONE ? wm_theme_now.desktop
                                                      : wm_theme_now.monitor_back;
}

// ---- Drawing --------------------------------------------------------------

static void flush_if_full(wm_cmd *c)
{
    if (c->n > sizeof c->b - 40)
        wm_cmd_flush(c);
}

static void fill_rect(wm_cmd *c, mon_rect r)
{
    WM_CMD(*c, fc_rect, (int16_t)r.x, (int16_t)r.y, (uint16_t)r.w, (uint16_t)r.h, fill_color(),
           true);
}

static void draw_line(wm_cmd *c, int i)
{
    mon_rect r = line_rect(i);
    fill_rect(c, r);
    if (text[i][0] != '\0')
        WM_CMD(*c, fc_text, (int16_t)r.x, (int16_t)r.y, FONT_SLOT, wm_theme_now.monitor,
               FC_TRANSPARENT, text[i], (uint16_t)strlen(text[i]));
}

static void draw_column(wm_cmd *c, int chart, int col, int run)
{
    mon_rect r = lay.chart[chart];
    int h = mon_hist_at(&hist[chart], col) * r.h / 100;
    if (h == 0)
        return;
    WM_CMD(*c, fc_rect, (int16_t)(r.x + col), (int16_t)(r.y + r.h - h), (uint16_t)run,
           (uint16_t)h, wm_theme_now.monitor, true);
}

// Columns [from, MON_HIST) of a chart, equal neighbors as one rectangle.
static void draw_chart(wm_cmd *c, int chart, int from)
{
    for (int col = from; col < MON_HIST;) {
        int v = mon_hist_at(&hist[chart], col), run = 1;
        while (col + run < MON_HIST && mon_hist_at(&hist[chart], col + run) == v)
            run++;
        draw_column(c, chart, col, run);
        col += run;
        flush_if_full(c);
    }
}

static void draw_sd_bar(wm_cmd *c)
{
    mon_rect r = lay.sd_bar;
    fill_rect(c, r);
    if (!sd_present)
        return;
    WM_CMD(*c, fc_rect, (int16_t)r.x, (int16_t)r.y, (uint16_t)r.w, (uint16_t)r.h,
           wm_theme_now.monitor, false);
    int inner = (r.w - 2) * sd_percent / 100;
    if (inner > 0)
        WM_CMD(*c, fc_rect, (int16_t)(r.x + 1), (int16_t)(r.y + 1), (uint16_t)inner,
               (uint16_t)(r.h - 2), wm_theme_now.monitor, true);
}

static void root_target(wm_cmd *c)
{
    WM_CMD(*c, fc_set_target, 0, FC_PART_CLIENT);   // also clears any clip
}

bool monitor_rect(wm_rect *r)
{
    if (!shown)
        return false;
    *r = (wm_rect){ (int16_t)lay.panel.x, (int16_t)lay.panel.y, (uint16_t)lay.panel.w,
                    (uint16_t)lay.panel.h };
    return true;
}

// The panel's part inside (x, y, w, h), whole from the stored state.
void monitor_paint(int x, int y, int w, int h)
{
    if (!shown)
        return;
    int x0 = x > lay.panel.x ? x : lay.panel.x, y0 = y > lay.panel.y ? y : lay.panel.y;
    int x1 = x + w < lay.panel.x + lay.panel.w ? x + w : lay.panel.x + lay.panel.w;
    int y1 = y + h < lay.panel.y + lay.panel.h ? y + h : lay.panel.y + lay.panel.h;
    if (x1 <= x0 || y1 <= y0)
        return;
    static wm_cmd c;   // off the stack: 8 KB, which the kernel's calls share
    root_target(&c);
    WM_CMD(c, fc_set_clip, (int16_t)x0, (int16_t)y0, (uint16_t)(x1 - x0), (uint16_t)(y1 - y0));
    fill_rect(&c, lay.panel);
    for (int i = 0; i < LINES; i++)
        draw_line(&c, i);
    for (int i = 0; i < MON_CHARTS; i++)
        draw_chart(&c, i, 0);
    draw_sd_bar(&c);
    root_target(&c);
    wm_cmd_flush(&c);
}

// ---- Sampling -------------------------------------------------------------

#define LINE_CHARS 20          // 120 px of 6-px characters

static void set_text(int i, const char *s, bool changed[LINES])
{
    char t[TEXT_MAX];
    snprintf(t, sizeof t, "%.*s", LINE_CHARS, s);
    if (strcmp(t, text[i]) != 0) {
        memcpy(text[i], t, sizeof t);
        changed[i] = true;
    }
}

// The SD label and bar: /sd's use, from the mount table.
static void sample_sd(bool changed[LINES], bool *bar_changed)
{
    ace_mount_t m[8];
    int n = ace_fs_mounts(m, 8);
    uint64_t size = 0, free_bytes = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(m[i].path, "/sd") == 0) {
            size = m[i].size;
            free_bytes = m[i].free;
        }
    }
    uint64_t tmp_size = 0, tmp_free = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(m[i].path, "/tmp") == 0) {
            tmp_size = m[i].size;
            tmp_free = m[i].free;
        }
    }
    char label[MON_LABEL_MAX];
    mon_tmp_label(tmp_size, tmp_free, label, sizeof label);
    set_text(L_TMP, label, changed);
    mon_sd_label(size, free_bytes, label, sizeof label);
    set_text(L_SD, label, changed);
    int pct = mon_percent(size > free_bytes ? size - free_bytes : 0, size);
    if (pct != sd_percent || (size != 0) != sd_present)
        *bar_changed = true;
    sd_percent = pct;
    sd_present = size != 0;
}

static void sample_net(bool changed[LINES])
{
    char host[48], line[48];
    if (ace_config_get("wifi", "hostname", "ace-of-clubs", host, sizeof host) != 0)
        snprintf(host, sizeof host, "ace-of-clubs");
    set_text(L_HOST, host, changed);
    ace_wifi_status_t st;
    if (ace_wifi_status(&st) == 0 && st.state == ACE_WIFI_CONNECTED) {
        char ip[20];
        wm_ip_text(st.ip, ip, sizeof ip);
        snprintf(line, sizeof line, "IP %s", ip);
        set_text(L_IP, line, changed);
        wm_pubip_set_connected(true);
        char pub[16];
        wm_pubip_get(pub);
        snprintf(line, sizeof line, "Public %s", pub[0] ? pub : "-");
        set_text(L_PUBLIC, line, changed);
    } else {
        wm_pubip_set_connected(false);
        set_text(L_IP, "Disconnected", changed);
        set_text(L_PUBLIC, "", changed);
    }
}

static void sample(bool changed[LINES], bool *bar_changed, bool pushed[MON_CHARTS])
{
    char label[MON_LABEL_MAX];
    ace_cpu_times_t cpu;
    int load = 0;
    if (ace_cpu_times(&cpu) == 0) {
        if (have_cpu)
            load = mon_cpu_percent(&last_cpu, &cpu);
        last_cpu = cpu;
        have_cpu = true;
    }
    mon_hist_push(&hist[MON_CPU], load);
    mon_cpu_label(load, label, sizeof label);
    set_text(L_CPU, label, changed);

    ace_mem_info_t mem = { 0 };
    ace_mem_info(&mem);
    int ram = mon_heap_percent(mem.internal.total, mem.internal.free);
    int psram = mon_heap_percent(mem.psram.total, mem.psram.free);
    mon_hist_push(&hist[MON_PSRAM], psram);
    mon_mem_label("RAM", ram, mem.internal.free, label, sizeof label);
    set_text(L_RAM, label, changed);
    mon_mem_label("PSRAM", psram, mem.psram.free, label, sizeof label);
    set_text(L_PSRAM, label, changed);
    pushed[MON_CPU] = pushed[MON_PSRAM] = true;

    int tenths = 0;
    mon_temp_label(ace_temperature(&tenths) == 0, tenths, label, sizeof label);
    set_text(L_TEMP, label, changed);

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    wm_uptime_text((long)now.tv_sec, label, sizeof label);
    set_text(L_UP, label, changed);

    sample_net(changed);
    if (--sd_countdown <= 0) {
        sd_countdown = SD_EVERY;
        sample_sd(changed, bar_changed);
    }
}

// One second's update: each chart scrolls one column left under its clip and
// gets the new column; a line is redrawn when its text changed. What a window
// covers comes back through the root's Expose (monitor_paint).
void monitor_tick(void)
{
    if (!shown || wm_now_ms() < next_ms)
        return;
    next_ms = wm_now_ms() + SAMPLE_MS;
    bool changed[LINES] = { false }, bar_changed = false, pushed[MON_CHARTS] = { false };
    sample(changed, &bar_changed, pushed);
    static wm_cmd c;
    for (int i = 0; i < MON_CHARTS; i++) {
        mon_rect r = lay.chart[i];
        root_target(&c);
        WM_CMD(c, fc_set_clip, (int16_t)r.x, (int16_t)r.y, (uint16_t)r.w, (uint16_t)r.h);
        WM_CMD(c, fc_scroll, 1, 0, fill_color());
        root_target(&c);
        draw_column(&c, i, MON_HIST - 1, 1);
    }
    for (int i = 0; i < LINES; i++) {
        if (changed[i])
            draw_line(&c, i);
        flush_if_full(&c);
    }
    if (bar_changed)
        draw_sd_bar(&c);
    wm_cmd_flush(&c);
}

int monitor_timeout(void)
{
    if (!shown)
        return -1;
    long ms = next_ms - wm_now_ms();
    return ms < 0 ? 0 : (int)ms;
}

// The panel's state from scratch: the theme says whether it shows, the
// screen where. Called from the desktop's setup, which then paints it.
void monitor_setup(void)
{
    shown = wm_theme_now.show_monitor;
    char url[PUBIP_URL_MAX];
    if (!shown || ace_config_get("wm", "public_ip_url", "http://api.ipify.org/", url,
                                 sizeof url) != 0)
        url[0] = '\0';
    wm_pubip_set_url(url);   // a changed URL starts a new lookup
    if (!shown) {
        wm_pubip_set_connected(false);
        return;
    }
    mon_layout_make(wm_screen_now.width, wm_theme_bar_h(&wm_theme_now), &lay);
    memset(hist, 0, sizeof hist);
    memset(text, 0, sizeof text);
    have_cpu = false;
    sd_countdown = 0;
    sd_percent = 0;
    sd_present = false;
    bool changed[LINES], bar, pushed[MON_CHARTS];
    sample(changed, &bar, pushed);
    next_ms = wm_now_ms() + SAMPLE_MS;
}
