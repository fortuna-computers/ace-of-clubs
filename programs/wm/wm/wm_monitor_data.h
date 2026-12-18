// The system monitor panel's rules (task 9.18b): sample history, percent
// math, text formatters and the layout. Plain C, host-tested
// (test/test_wm_monitor.c); wm_monitor.c samples the kernel and draws them.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ace/sys.h>

#define MON_HIST 120               // samples kept, one per chart column
#define MON_LABEL_MAX 40

typedef struct {
    uint8_t v[MON_HIST];           // ring: percent 0-100
    int next;                      // where the next sample goes
    int count;                     // samples held, up to MON_HIST
} mon_hist;

void mon_hist_push(mon_hist *h, int percent);
// Column 0 (left, oldest) to MON_HIST - 1 (right, newest); columns with no
// sample yet read 0.
int mon_hist_at(const mon_hist *h, int col);

// Load over the interval between two samples, both cores together: 0 when no
// time passed, 100 at most (clock skew).
int mon_cpu_percent(const ace_cpu_times_t *before, const ace_cpu_times_t *now);
// Used share of a heap: 0 when total is 0 or free > total.
int mon_heap_percent(size_t total, size_t free);
// bytes of used in size, 0 when size is 0; 100 at most.
int mon_percent(uint64_t used, uint64_t size);

// "0K", "176K", "7.0M", "15M", "1.2G", "15G": under 1 MiB whole KiB (cut),
// else the unit with one decimal under 10, rounded.
void mon_size_text(uint64_t bytes, char *buf, size_t size);

void mon_cpu_label(int percent, char *buf, size_t size);                      // "CPU 23%"
void mon_mem_label(const char *name, int percent, uint64_t free_bytes, char *buf,
                   size_t size);                                              // "RAM 45% 176K free"
void mon_temp_label(bool ok, int tenths, char *buf, size_t size);             // "Temp 41.5 C"
// "SD 1.2G / 15G" (used / size); "No SD card" when size is 0.
void mon_sd_label(uint64_t size, uint64_t free_bytes, char *buf, size_t size_buf);
// "RAM drive 12K / 2.0M" (used / size); "" when size is 0 (no RAM drive).
void mon_tmp_label(uint64_t size, uint64_t free_bytes, char *buf, size_t size_buf);

// ---- Layout ---------------------------------------------------------------

typedef struct {
    int x, y, w, h;
} mon_rect;

// Charts: CPU and PSRAM. The internal RAM is a text line only (no history).
enum { MON_CPU, MON_PSRAM, MON_CHARTS };

typedef struct {
    mon_rect panel;
    mon_rect label[MON_CHARTS], chart[MON_CHARTS];
    mon_rect ram;                       // RAM text line, between the two charts
    mon_rect temp, up, host, ip, pub;   // text lines
    mon_rect sd_label, sd_bar;
    mon_rect tmp;                       // RAM drive line (empty text when none)
} mon_layout;

// The panel on a screen of screen_w, under a bar of bar_h: always the
// connected case's size, so the rectangle never changes.
void mon_layout_make(int screen_w, int bar_h, mon_layout *out);
